// Hanging bars (truss.h, HangingBar): clamped under a truss's chord or a pipe,
// laid as pipes, so what hangs on their crossbars hangs as on any pipe.
#include "plan.h"

#include <QLocale>
#include <QUuid>
#include <QtMath>

#include "truss.h"

namespace {
// How far from the end of what it hangs on a clamp goes, mm.
constexpr double kClampEnd = 50;
// How near a stem's clamp is to the tube it holds, mm.
constexpr double kHeld = 30;
// A rolling base, judged from its maker's picture, mm: its two feet run this
// far from the stems on one side and the other, their middle this high, its
// castors (ø 100 on their forks) this long, wide and high, in from the feet's ends.
constexpr double kFootShort = 250, kFootLong = 500, kFootUp = 155;
constexpr double kCastorLong = 100, kCastorWide = 40, kCastorHigh = 130, kCastorIn = 60;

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
        out.append(QVariantMap{{QStringLiteral("id"), b.id},
                               {QStringLiteral("label"), (b.rolls          ? tr("%1 SUHB / SUHBN")
                                                          : b.stems > 1    ? tr("%1 H bar")
                                                          : b.telescopic() ? tr("%1 telescopic T bar")
                                                                           : tr("%1 T bar")).arg(b.maker)},
                               {QStringLiteral("maker"), b.maker},
                               {QStringLiteral("series"), b.rolls ? tr("SUHB / SUHBN") : b.stems > 1 ? tr("H bar") : b.telescopic() ? tr("Telescopic T bar") : tr("T bar")},
                               {QStringLiteral("shape"), QStringLiteral("bar")}, {QStringLiteral("width"), b.width},
                               {QStringLiteral("module"), b.module}, {QStringLiteral("most"), b.module > 0 ? qRound(b.lengths.last() / b.module) : 0},
                               {QStringLiteral("rolls"), b.rolls},
                               {QStringLiteral("detail"), b.rolls ? tr("rolling base with H bar elements · load not given")
                                    : b.telescopic()
                                    ? tr("one crossbar %1 mm · %2 kg at most, up to %3 m").arg(b.width).arg(b.maxKg).arg(QLocale().toString(b.ratedTo / 1000, 'g', 4))
                                    : tr("crossbars %1 mm, every %2 mm · %3 kg at most").arg(b.width).arg(b.pitch).arg(b.maxKg)}});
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
    if (bar->rolls) {
        // On the floor or the stage there.
        const double r = qDegreesToRadians(angle);
        const QPointF half(std::cos(r) * bar->width / 2, std::sin(r) * bar->width / 2);
        return {{QStringLiteral("x1"), x - half.x()}, {QStringLiteral("y1"), y - half.y()},
                {QStringLiteral("x2"), x + half.x()}, {QStringLiteral("y2"), y + half.y()},
                {QStringLiteral("height"), floorAt(QPointF(x, y))}, {QStringLiteral("pipe"), QString()}, {QStringLiteral("snapped"), false}};
    }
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
    const QString name = bar.rolls ? tr("Rolling stand %1") : bar.stems > 1 ? tr("H bar %1") : tr("T bar %1");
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
    if (bar.rolls) {
        for (double up : bar.rungs(l))
            add(a, b, z + up, 0);
        for (const QPointF &foot : {a, b})
            add(foot, foot, z + kFootUp, bar.head + l - kFootUp);
        // Its base: a beam from stem to stem, and a foot across under each.
        add(a, b, z + kFootUp, 0);
        const QPointF along = (b - a) / std::max(1.0, QLineF(a, b).length()), across(-along.y(), along.x());
        for (const QPointF &foot : {a, b}) {
            add(foot + across * kFootShort, foot - across * kFootLong, z + kFootUp, 0);
            for (double at : {kFootShort - kCastorIn, kCastorIn - kFootLong}) {
                Tape t;
                t.uuid = newId();
                t.kind = QStringLiteral("box");
                // Its corners as they are once turned, along the foot.
                const QPointF mid = foot + across * at, half = across * kCastorLong / 2 - along * kCastorWide / 2;
                t.a = mid - half;
                t.b = mid + half;
                t.rotation = qRadiansToDegrees(std::atan2(across.y(), across.x()));
                t.base = z;
                t.tall = kCastorHigh;
                t.heightHidden = true;
                t.layer = m_currentLayer;
                t.group = group;
                m_tapes.append(t);
                made.append(t.uuid);
            }
        }
        m_selection = made;
        emit selectionChanged();
        commit();
        return made.first();
    }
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

QString Plan::rollingStandAt(const QPointF &p, double tolerance, const QString &view) const {
    for (const Pipe &on : m_pipes) {
        const HangingBar *bar = HangingBar::find(on.bar);
        if (!bar || !bar->rolls || on.group.isEmpty() || !isVisible(on))
            continue;
        if ((view.isEmpty() ? distanceTo(p, on.a, on.b) : distanceTo(p, project(view, on.a3()), project(view, on.b3()))) <= tolerance)
            return on.group;
    }
    return {};
}

QHash<QString, const Pipe *> Plan::rollingBeams() const {
    // As long as its crossbars, and lower than them.
    QHash<QString, const Pipe *> out;
    for (const Pipe &p : m_pipes) {
        if (p.bar.isEmpty() || p.group.isEmpty() || !p.isLevel())
            continue;
        const HangingBar *bar = HangingBar::find(p.bar);
        if (!bar || !bar->rolls || std::abs(p.trueLength() - bar->width) >= 1)
            continue;
        const Pipe *&beam = out[p.group];
        if (!beam || p.height < beam->height)
            beam = &p;
    }
    return out;
}

double Plan::rollingFloor(const Pipe &beam) {
    return beam.height - kFootUp;
}

void Plan::groundRolling() {
    const auto beams = rollingBeams();
    for (auto it = beams.cbegin(); it != beams.cend(); ++it)
        if (const double z = rollingFloor(**it); std::abs(z - floorAt((*it)->center())) < 1)
            m_grounded.rolling.insert(it.key(), z);
}

void Plan::settleRolling() {
    const auto beams = rollingBeams();
    for (auto it = beams.cbegin(); it != beams.cend(); ++it) {
        // Lifted off the floor by hand, it stays there.
        const double z = rollingFloor(**it);
        const auto was = m_grounded.rolling.constFind(it.key());
        if (std::abs(z) >= 1 && (was == m_grounded.rolling.cend() || std::abs(z - *was) >= 1))
            continue;
        const double up = floorAt((*it)->center()) - z;
        if (std::abs(up) < 0.5)
            continue;
        const QString bar = (*it)->bar;
        for (Pipe &p : m_pipes) {
            if (p.group != it.key() || p.bar != bar)
                continue;
            p.height += up;
            for (Fixture &f : m_fixtures)
                if (f.pipe == p.uuid) {
                    f.z += up; // on a stem, as high on it as it was
                    rehang(f, p);
                }
        }
        for (Tape &t : m_tapes) // its castors, not what else was grouped with it
            if (t.group == it.key() && t.isBox() && !t.stage && std::abs(t.tall - kCastorHigh) < 1 && std::abs(t.base - z) < 1)
                t.base += up;
    }
}

QString Plan::raiseStand(const QString &group, double length) {
    const Pipe *beam = rollingBeams().value(group);
    const HangingBar *bar = beam ? HangingBar::find(beam->bar) : nullptr;
    if (!beam)
        return {};
    const double was = beam->barLength, now = std::min(was + length, bar->lengths.last());
    if (now - was < 1)
        return {};
    checkpoint();
    const Pipe like = *beam;
    QStringList all;
    for (Pipe &p : m_pipes) {
        if (p.group != group || p.bar != bar->id)
            continue;
        p.barLength = now;
        if (isTower(p)) // its upper end goes up, whichever it is
            p.rise > 0 ? p.rise += now - was : (p.height += now - was, p.rise -= now - was);
        all.append(p.uuid);
    }
    for (double up : bar->rungs(now))
        if (up > bar->head + was) {
            Pipe p = like;
            p.uuid = newId();
            p.height = like.height - kFootUp + up;
            p.labelHidden = true;
            p.barLength = now;
            m_pipes.append(p);
            all.append(p.uuid);
        }
    for (const Tape &t : std::as_const(m_tapes)) // its castors
        if (t.group == group)
            all.append(t.uuid);
    m_selection = all;
    emit selectionChanged();
    commit();
    return like.uuid;
}

QString Plan::addHangingBar(const QString &id, double length, double x, double y, double angle, double tolerance) {
    const HangingBar *bar = HangingBar::find(id);
    // On a rolling stand, elements are put on its top.
    if (bar && bar->module > 0)
        if (const QString stand = rollingStandAt(QPointF(x, y), std::min(tolerance, 150.0)); !stand.isEmpty()) {
            const QString raised = raiseStand(stand, length);
            if (!raised.isEmpty() || bar->rolls)
                return raised; // full, an H goes on what is over it
        }
    if (bar && bar->module > 0 && !bar->rolls)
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
    if (bar->module > 0)
        if (const QString stand = rollingStandAt(QPointF(u, v), std::min(tolerance, 60.0), view); !stand.isEmpty())
            return raiseStand(stand, length);
    if (bar->rolls) {
        // On the floor, on the view's middle line, as a stand.
        const QVector3D right = viewAxes(view).right;
        return layBar(*bar, length, barSnap(right.x() * u, right.y() * u, id, 0, 0));
    }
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
    if (!bar || bar->rolls || !isTower(stem))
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
