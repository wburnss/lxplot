// Hanging bars (truss.h, HangingBar): clamped under a truss's chord or a pipe,
// laid as pipes, so what hangs on their crossbars hangs as on any pipe.
#include "plan.h"

#include <QUuid>
#include <QtMath>

#include "truss.h"

namespace {
// How far from the end of what it hangs on a clamp goes, mm.
constexpr double kClampEnd = 50;
// How near a stem's clamp is to the tube it holds, mm.
constexpr double kHeld = 30;

// How far p is from a -> b.
double distanceTo(const QPointF &p, const QPointF &a, const QPointF &b) {
    const QPointF ab = b - a;
    const double len2 = QPointF::dotProduct(ab, ab);
    const double t = len2 > 0 ? std::clamp(QPointF::dotProduct(p - a, ab) / len2, 0.0, 1.0) : 0;
    return QLineF(p, a + ab * t).length();
}

QString newId() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}
} // namespace

QVariantList Plan::hangingBars() const {
    QVariantList out;
    for (const HangingBar &b : HangingBar::all())
        out.append(QVariantMap{{QStringLiteral("id"), b.id}, {QStringLiteral("label"), b.stems > 1 ? tr("%1 H bar").arg(b.maker) : tr("%1 T bar").arg(b.maker)},
                               {QStringLiteral("maker"), b.maker}, {QStringLiteral("series"), b.stems > 1 ? tr("H bar") : tr("T bar")},
                               {QStringLiteral("shape"), QStringLiteral("bar")}, {QStringLiteral("width"), b.width},
                               {QStringLiteral("module"), b.module}, {QStringLiteral("most"), b.module > 0 ? qRound(b.lengths.last() / b.module) : 0},
                               {QStringLiteral("detail"), tr("crossbars %1 mm, every %2 mm · %3 kg at most").arg(b.width).arg(b.pitch).arg(b.maxKg)}});
    return out;
}

QVariantList Plan::barLengths(const QString &id) const {
    QVariantList out;
    if (const HangingBar *b = HangingBar::find(id))
        for (double l : b->lengths)
            out.append(QVariantMap{{QStringLiteral("length"), l}, {QStringLiteral("weight"), 0}});
    return out;
}

QVariantMap Plan::barOn(const Chord &chord, double t, const HangingBar &bar, double angle, const QString &pipe) {
    const QVector3D along = chord.b - chord.a;
    const double length = along.length();
    // Both clamps on it, when it is long enough.
    const double room = length > 0 ? std::min(0.5, (kClampEnd + (bar.stems > 1 ? bar.width / 2 : 0)) / length) : 0.5;
    const QVector3D at = chord.at(std::clamp(t, room, 1 - room));
    const double turn = std::atan2(along.y(), along.x()) + (bar.stems > 1 ? 0 : qDegreesToRadians(angle));
    const QPointF half(std::cos(turn) * bar.width / 2, std::sin(turn) * bar.width / 2), mid(at.x(), at.y());
    return {{QStringLiteral("x1"), mid.x() - half.x()}, {QStringLiteral("y1"), mid.y() - half.y()},
            {QStringLiteral("x2"), mid.x() + half.x()}, {QStringLiteral("y2"), mid.y() + half.y()},
            {QStringLiteral("height"), at.z()}, {QStringLiteral("pipe"), pipe}, {QStringLiteral("snapped"), !pipe.isEmpty()}};
}

QVariantMap Plan::barSnap(double x, double y, const QString &id, double angle, double tolerance) const {
    const HangingBar *bar = HangingBar::find(id);
    if (!bar)
        return {};
    const QPointF p(x, y);
    double best = tolerance;
    QVariantMap out;
    for (const Pipe &pipe : m_pipes) {
        if (!isVisible(pipe) || isTower(pipe) || !pipe.bar.isEmpty())
            continue;
        for (const Chord &c : chordsOf(pipe)) {
            if (c.upper)
                continue;
            const QPointF a(c.a.x(), c.a.y()), ab = QPointF(c.b.x(), c.b.y()) - a;
            const double len2 = QPointF::dotProduct(ab, ab);
            if (len2 <= 0)
                continue;
            const double t = std::clamp(QPointF::dotProduct(p - a, ab) / len2, 0.0, 1.0);
            const double d = QLineF(p, a + ab * t).length();
            if (d < best) {
                best = d;
                out = barOn(c, t, *bar, angle, pipe.uuid);
            }
        }
    }
    if (!out.isEmpty())
        return out;
    // Nothing there: as on a tube at 6 m, to be raised or lowered after.
    const double r = qDegreesToRadians(angle);
    const QVector3D along(float(std::cos(r) * 1000), float(std::sin(r) * 1000), 0), mid(float(x), float(y), 6000);
    return barOn({mid - along, mid + along, 24, false, {}}, 0.5, *bar, 0, {});
}

QString Plan::layBar(const HangingBar &bar, double length, const QVariantMap &at) {
    if (at.isEmpty())
        return {};
    // The nearest length it is sold in.
    double l = bar.lengths.first();
    for (double k : bar.lengths)
        if (std::abs(k - length) < std::abs(l - length))
            l = k;
    const QPointF a(at.value(QStringLiteral("x1")).toDouble(), at.value(QStringLiteral("y1")).toDouble());
    const QPointF b(at.value(QStringLiteral("x2")).toDouble(), at.value(QStringLiteral("y2")).toDouble());
    const double z = at.value(QStringLiteral("height")).toDouble();
    checkpoint();
    const QString name = bar.stems > 1 ? tr("H bar %1") : tr("T bar %1");
    int n = 1;
    const auto taken = [&](const QString &s) {
        return std::any_of(m_pipes.cbegin(), m_pipes.cend(), [&](const Pipe &p) { return p.name == s; });
    };
    while (taken(name.arg(n)))
        ++n;
    const QString group = newId();
    QStringList made;
    const auto add = [&](const QPointF &from, const QPointF &to, double height, double rise) {
        Pipe p;
        p.uuid = newId();
        p.a = from;
        p.b = to;
        p.height = height;
        p.rise = rise;
        p.name = name.arg(n);
        p.layer = m_currentLayer;
        p.group = group;
        p.bar = bar.id;
        p.barLength = l;
        p.labelHidden = !made.isEmpty(); // one name for them all, they lie over each other
        m_pipes.append(p);
        made.append(p.uuid);
    };
    for (double down : bar.rungs(l))
        add(a, b, z - down, 0);
    const double top = z - bar.top, bottom = z - bar.head - l;
    if (bar.stems > 1) {
        add(a, a, top, bottom - top);
        add(b, b, top, bottom - top);
    } else {
        add((a + b) / 2, (a + b) / 2, top, bottom - top);
    }
    m_selection = made;
    emit selectionChanged();
    commit();
    return made.first();
}

QString Plan::extendBar(const HangingBar &bar, const QString &group, double length) {
    const Pipe *first = nullptr; // its highest crossbar, the others are under it
    for (const Pipe &p : m_pipes)
        if (p.group == group && p.bar == bar.id && p.isLevel() && (!first || p.height > first->height))
            first = &p;
    if (!first)
        return {};
    const double was = first->barLength, now = std::min(was + length, bar.lengths.last());
    if (now - was < 1)
        return first->uuid; // as long as it goes
    checkpoint();
    const Pipe like = *first;
    QStringList all;
    for (Pipe &p : m_pipes) {
        if (p.group != group || p.bar != bar.id)
            continue;
        p.barLength = now;
        if (isTower(p)) // from either end, its lower one goes down
            p.rise < 0 ? p.rise -= now - was : (p.height -= now - was, p.rise += now - was);
        all.append(p.uuid);
    }
    for (double down : bar.rungs(now))
        if (down > bar.head + was) {
            Pipe p = like;
            p.uuid = newId();
            p.height = like.height + bar.firstRung - down;
            p.barLength = now;
            p.labelHidden = true;
            m_pipes.append(p);
            all.append(p.uuid);
        }
    m_selection = all;
    emit selectionChanged();
    commit();
    return like.uuid;
}

QString Plan::addHangingBar(const QString &id, double length, double x, double y, double angle, double tolerance) {
    const HangingBar *bar = HangingBar::find(id);
    if (bar && bar->module > 0)
        for (const Pipe &p : std::as_const(m_pipes)) {
            if (p.bar != id || p.group.isEmpty() || !p.isLevel() || !isVisible(p))
                continue;
            if (distanceTo(QPointF(x, y), p.a, p.b) <= std::min(tolerance, 150.0))
                return extendBar(*bar, QString(p.group), length);
        }
    return bar ? layBar(*bar, length, barSnap(x, y, id, angle, tolerance)) : QString();
}

QString Plan::addHangingBarInView(const QString &view, const QString &id, double length, double u, double v, double tolerance) {
    const HangingBar *bar = HangingBar::find(id);
    if (!bar || !isElevation(view))
        return {};
    const QPointF p(u, v);
    if (bar->module > 0)
        for (const Pipe &on : std::as_const(m_pipes)) {
            if (on.bar != id || on.group.isEmpty() || !isVisible(on))
                continue;
            if (distanceTo(p, project(view, on.a3()), project(view, on.b3())) <= std::min(tolerance, 60.0))
                return extendBar(*bar, QString(on.group), length);
        }
    double best = tolerance;
    QVariantMap at;
    for (const Pipe &pipe : m_pipes) {
        if (!isVisible(pipe) || isTower(pipe) || !pipe.bar.isEmpty())
            continue;
        for (const Chord &c : chordsOf(pipe)) {
            if (c.upper)
                continue;
            const QPointF a = project(view, c.a), ab = project(view, c.b) - a;
            const double len2 = QPointF::dotProduct(ab, ab);
            // Seen from its end: its middle.
            const double t = len2 > 1 ? std::clamp(QPointF::dotProduct(p - a, ab) / len2, 0.0, 1.0) : 0.5;
            const double d = QLineF(p, a + ab * t).length();
            if (d < best) {
                best = d;
                at = barOn(c, t, *bar, 0, pipe.uuid);
            }
        }
    }
    return layBar(*bar, length, at);
}

int Plan::barHost(const Pipe &stem) const {
    const HangingBar *bar = HangingBar::find(stem.bar);
    if (!bar || !isTower(stem))
        return -1;
    const QVector3D clamp(float(stem.a.x()), float(stem.a.y()), float(std::max(stem.height, stem.height + stem.rise) + bar->top));
    for (int i = 0; i < m_pipes.size(); ++i) {
        const Pipe &p = m_pipes[i];
        if (p.uuid == stem.uuid || (!stem.group.isEmpty() && p.group == stem.group) || !isVisible(p))
            continue;
        for (const Chord &c : chordsOf(p)) {
            const QVector3D ab = c.b - c.a;
            const float len2 = ab.lengthSquared();
            const float t = len2 > 0 ? std::clamp(QVector3D::dotProduct(clamp - c.a, ab) / len2, 0.f, 1.f) : 0.f;
            if ((c.a + ab * t - clamp).length() < kHeld)
                return i;
        }
    }
    return -1;
}
