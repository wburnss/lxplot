// Hanging a fixture from any view on the chord pointed at: in an elevation, in
// 3D, and on a tower, whose chords stand upright. There a fixture is held off
// the chord's side: its base against it and its beam out, or, a body on a
// yoke, hanging upright from a side arm.
#include "plan.h"

#include <QtMath>

#include "gdtf.h"
#include "library.h"
#include "truss.h"

namespace {
// How close to an upright chord a click from above hangs on it, mm.
constexpr double kOntoTower = 150;
// How near the end of a tower a clamp goes, mm.
constexpr double kTowerEnd = 60;

QPointF flat(const QVector3D &v) {
    return QPointF(v.x(), v.y());
}
double degreesOf(const QPointF &d) {
    return qRadiansToDegrees(std::atan2(d.y(), d.x()));
}
double turned(double degrees) {
    const double r = std::fmod(degrees, 360);
    return r < 0 ? r + 360 : r;
}
// Where on a -> b the point nearest p is, 0 to 1, and how far from it.
double nearestOn(const QPointF &p, const QPointF &a, const QPointF &b, double *distance) {
    const QPointF ab = b - a;
    const double len2 = QPointF::dotProduct(ab, ab);
    const double t = len2 > 0 ? std::clamp(QPointF::dotProduct(p - a, ab) / len2, 0.0, 1.0) : 0;
    *distance = QLineF(p, a + ab * t).length();
    return t;
}
} // namespace

bool Plan::isTower(const Pipe &p) {
    return !p.isCorner() && !p.isStand() && std::abs(p.rise) > 100 && std::abs(p.rise) > 3 * p.length();
}

QList<Plan::Chord> Plan::chordsOf(const Pipe &p) {
    QList<Chord> out;
    if (p.isCorner() || p.isStand() || p.trueLength() <= 0)
        return out;
    const TrussModel *truss = TrussModel::find(p.truss);
    if (!isTower(p)) {
        const double radius = truss ? truss->chord / 2 : 24;
        for (const Rail &r : rails(p, true)) {
            const double up = radius + kClampDrop; // a rail is where a clamp under its tube holds
            out.append({QVector3D(float(r.a.x()), float(r.a.y()), float(r.z + up)),
                        QVector3D(float(r.b.x()), float(r.b.y()), float(r.zb + up)), radius, r.upper, {}});
        }
        return out;
    }
    QVector3D along, across, up;
    p.frame(&along, &across, &up);
    const QVector3D middle(0, 0, float(truss ? truss->height / 2 : 0));
    const QList<QVector3D> faces{across, -across, up, -up};
    auto add = [&](const QVector3D &off, double radius) {
        Chord c{p.a3() + middle + off, p.b3() + middle + off, radius, false, {}};
        // Out of the truss, square to its faces.
        for (const QVector3D &face : faces)
            if (QPointF d = flat(face); QVector3D::dotProduct(face, off) > -1 && std::hypot(d.x(), d.y()) > 0.1)
                c.faces.append(d / std::hypot(d.x(), d.y()));
        out.append(c);
    };
    if (!truss)
        add({}, 24);
    else
        for (const auto &[y, z] : truss->chords())
            add(across * float(y) + up * float(z - truss->height / 2), truss->chord / 2);
    return out;
}

double Plan::towerReach(const Fixture &f, const Chord &c) const {
    // On an arm, its body clear of the chord.
    const GdtfType *type = m_library ? m_library->visual(f.type) : nullptr;
    double arm = 0;
    if (type && type->tiltJoint > 0) {
        const QRectF b = type->bounds();
        arm = std::clamp(std::max(b.width(), b.height()) * 1000 / 2, 100.0, 400.0);
    }
    return c.radius + kClampDrop + arm;
}

bool Plan::sideOf(const Fixture &f, const Pipe &p, int *chord, QPointF *face) const {
    const QList<Chord> chords = chordsOf(p);
    double best = 1e18;
    for (int i = 0; i < chords.size(); ++i) {
        const QPointF off = f.pos - flat(chords[i].at(chords[i].alongAt(f.z)));
        for (const QPointF &d : chords[i].faces) {
            const double away = QLineF(off, d * towerReach(f, chords[i])).length();
            if (away < best - 0.01) {
                best = away;
                *chord = i;
                *face = d;
            }
        }
    }
    return best < 1e18;
}

void Plan::offTower(Fixture &f) const {
    // Its base no longer against an upright chord: hung plainly again.
    const Pipe *p = pipe(f.pipe);
    if (!p || !isTower(*p))
        return;
    const GdtfType *type = m_library ? m_library->visual(f.type) : nullptr;
    if (!(type && type->tiltJoint > 0) && std::abs(f.roll - 90) < 1)
        f.rotation = f.tilt = f.roll = 0;
}

void Plan::hold(Fixture &f, const Hold &h) const {
    const Pipe *p = pipe(h.pipe);
    if (!p)
        return;
    if (p->isStand()) {
        offTower(f);
        f.pipe = p->uuid;
        f.pos = p->a;
        f.z = p->standTop();
        f.standing = true;
        return;
    }
    const QList<Chord> chords = chordsOf(*p);
    if (h.chord < 0 || h.chord >= chords.size())
        return;
    const Chord &c = chords[h.chord];
    if (!isTower(*p)) {
        offTower(f);
        const QVector3D at = c.at(h.t);
        f.pipe = p->uuid;
        f.pos = flat(at);
        f.standing = c.upper;
        f.z = at.z() + (c.upper ? 1 : -1) * (c.radius + (c.upper ? 0 : kClampDrop));
        return;
    }
    if (c.faces.isEmpty())
        return;
    const Pipe *was = pipe(f.pipe);
    QPointF before;
    int chordBefore = 0;
    const GdtfType *type = m_library ? m_library->visual(f.type) : nullptr;
    const bool arm = type && type->tiltJoint > 0;
    if (was && isTower(*was) && !f.standing && sideOf(f, *was, &chordBefore, &before)) {
        // Turned to its new face, aimed off it as it was.
        f.rotation = turned(f.rotation + degreesOf(h.face) - degreesOf(before));
    } else if (arm) {
        // Its front, which faces the audience unturned, away from the tower.
        f.rotation = turned(degreesOf(h.face) + 90);
        f.roll = 0;
    } else {
        // Rolled a quarter turn its base points along X: that toward the chord.
        f.tilt = 0;
        f.roll = 90;
        f.rotation = turned(degreesOf(h.face) + 180);
    }
    const double end = std::min(0.5, kTowerEnd / std::max(1.0, double((c.b - c.a).length())));
    const QVector3D at = c.at(std::clamp(h.t, end, 1 - end));
    f.pipe = p->uuid;
    f.standing = false;
    f.pos = flat(at) + h.face * towerReach(f, c);
    f.z = at.z();
}

void Plan::slideOnTower(Fixture &f, const Pipe &p) const {
    int chord = 0;
    QPointF face;
    if (!sideOf(f, p, &chord, &face))
        return;
    const Chord c = chordsOf(p)[chord];
    const double end = std::min(0.5, kTowerEnd / std::max(1.0, double((c.b - c.a).length())));
    const QVector3D at = c.at(std::clamp(c.alongAt(f.z), end, 1 - end));
    f.pos = flat(at) + face * towerReach(f, c);
    f.z = at.z();
    f.standing = false;
}

QPointF Plan::faceToward(const Chord &c, const QPointF &toward) {
    QPointF best;
    double most = -1e18;
    for (const QPointF &d : c.faces)
        if (const double dot = QPointF::dotProduct(d, toward); dot > most + 1e-4) {
            most = dot;
            best = d;
        }
    return best;
}

bool Plan::towerFromAbove(const Fixture &f, Hold *h, double *distance) const {
    double best = kOntoTower;
    bool found = false;
    for (const Pipe &p : m_pipes) {
        if (!isTower(p) || !isVisible(p))
            continue;
        const QList<Chord> chords = chordsOf(p);
        // Already on it: near its place on it is still on it.
        int was = -1;
        QPointF wasFace;
        if (f.pipe == p.uuid)
            sideOf(f, p, &was, &wasFace);
        for (int i = 0; i < chords.size(); ++i) {
            const Chord &c = chords[i];
            const double t = c.alongAt(f.z);
            const QPointF off = f.pos - flat(c.at(t));
            double d = QLineF(QPointF(), off).length();
            QPointF face = faceToward(c, off);
            if (i == was)
                if (const double held = QLineF(off, wasFace * towerReach(f, c)).length(); held < d) {
                    d = held;
                    face = wasFace;
                }
            if (d < best) {
                best = d;
                *h = {p.uuid, i, t, face};
                found = true;
            }
        }
    }
    *distance = best;
    return found;
}

bool Plan::holdInView(const QString &view, const QPointF &p, double tolerance, bool behind, const QVector3D &from, const QString &keep,
                      Hold *hold) const {
    if (!isElevation(view) || tolerance <= 0)
        return false;
    const ViewAxes axes = viewAxes(view);
    struct Near {
        Hold hold;
        double distance, depth; // from the pointer, and toward the viewer
    };
    QList<Near> near;
    for (const Pipe &pipe : m_pipes) {
        if (!isVisible(pipe) || pipe.isCorner())
            continue;
        double d = 0;
        if (pipe.isStand()) {
            const QVector3D top(float(pipe.a.x()), float(pipe.a.y()), float(pipe.standTop()));
            nearestOn(p, project(view, pipe.a3()), project(view, top), &d);
            if (d <= tolerance)
                near.append({{pipe.uuid, 0, 0, {}}, d, QVector3D::dotProduct(top, axes.toward)});
            continue;
        }
        const QList<Chord> chords = chordsOf(pipe);
        for (int i = 0; i < chords.size(); ++i) {
            const Chord &c = chords[i];
            const QPointF a = project(view, c.a), b = project(view, c.b);
            double t = nearestOn(p, a, b, &d);
            // Or near where a fixture on it is held, a clamp under the tube or on it.
            if (!isTower(pipe)) {
                const QPointF off(0, c.upper ? c.radius : -c.radius - kClampDrop);
                double held = 0;
                nearestOn(p, a + off, b + off, &held);
                d = std::min(d, held);
            }
            // Seen end on: as deep along it as it was.
            if (QLineF(a, b).length() < 1) {
                const QVector3D run = c.b - c.a;
                t = std::clamp(double(QVector3D::dotProduct(from - c.a, run) / run.lengthSquared()), 0.0, 1.0);
            }
            if (d <= tolerance)
                near.append({{pipe.uuid, i, t, faceToward(c, flat(axes.toward))}, d, QVector3D::dotProduct(c.at(t), axes.toward)});
        }
    }
    if (near.isEmpty())
        return false;
    // As good as on the nearest: of these the one nearest the viewer (or, a
    // drag along one, the one it was on), or the next behind.
    double closest = tolerance;
    for (const Near &n : std::as_const(near))
        closest = std::min(closest, n.distance);
    near.removeIf([&](const Near &n) { return n.distance > closest + std::max(2.0, tolerance / 5); });
    std::stable_sort(near.begin(), near.end(), [](const Near &a, const Near &b) {
        return std::abs(a.depth - b.depth) > 1 ? a.depth > b.depth : a.distance < b.distance;
    });
    if (behind) {
        for (const Near &n : std::as_const(near))
            if (n.depth < near.first().depth - 1) {
                *hold = n.hold;
                return true;
            }
    } else if (!keep.isEmpty()) {
        for (const Near &n : std::as_const(near))
            if (n.hold.pipe == keep) {
                *hold = n.hold;
                return true;
            }
    }
    *hold = near.first().hold;
    return true;
}

QVariantMap Plan::describeHold(const Hold &h) const {
    const Pipe *p = pipe(h.pipe);
    if (!p)
        return {};
    QVariantMap out{{QStringLiteral("pipe"), h.pipe}, {QStringLiteral("name"), positionName(*p)}, {QStringLiteral("chord"), h.chord}};
    if (p->isStand())
        return out;
    const QList<Chord> chords = chordsOf(*p);
    if (h.chord < 0 || h.chord >= chords.size())
        return {};
    const QVector3D at = chords[h.chord].at(h.t);
    out.insert(QStringLiteral("x"), at.x());
    out.insert(QStringLiteral("y"), at.y());
    out.insert(QStringLiteral("z"), at.z());
    if (chords.size() > 1)
        out.insert(QStringLiteral("label"), chordLabels(*p).value(h.chord));
    return out;
}

QStringList Plan::chordLabels(const Pipe &p) const {
    const QList<Chord> chords = chordsOf(p);
    QVector3D middle;
    for (const Chord &c : chords)
        middle += c.at(0.5) / float(chords.size());
    const bool tower = isTower(p);
    QStringList out;
    for (const Chord &c : chords) {
        const QVector3D off = c.at(0.5) - middle;
        QStringList words;
        if (!tower && chords.size() > 1)
            words.append(c.upper ? tr("top") : tr("bottom"));
        if (std::abs(off.y()) > 20)
            words.append(off.y() < 0 ? tr("downstage") : tr("upstage"));
        if (std::abs(off.x()) > 20)
            words.append(off.x() < 0 ? tr("audience's left") : tr("audience's right"));
        out.append(words.isEmpty() ? tr("middle") : words.join(QStringLiteral(", ")));
    }
    // Two alike: told apart by their numbers.
    for (int i = 0; i < out.size(); ++i)
        if (out.count(out[i]) > 1) {
            const QString same = out[i];
            int n = 0;
            for (QString &label : out)
                if (label == same)
                    label = QStringLiteral("%1 %2").arg(same).arg(++n);
        }
    return out;
}

int Plan::chordOf(const Fixture &f) const {
    const Pipe *p = pipe(f.pipe);
    if (!p || p->isStand())
        return -1;
    int best = -1;
    if (isTower(*p)) {
        QPointF face;
        return sideOf(f, *p, &best, &face) ? best : -1;
    }
    const QList<Chord> chords = chordsOf(*p);
    double nearest = 1e18;
    for (int i = 0; i < chords.size(); ++i) {
        if (chords[i].upper != f.standing)
            continue;
        double d = 0;
        nearestOn(f.pos, flat(chords[i].a), flat(chords[i].b), &d);
        if (d < nearest - 0.5) {
            nearest = d;
            best = i;
        }
    }
    return best;
}

void Plan::toChord(Fixture &f, int chord, bool nextFace) const {
    const Pipe *p = pipe(f.pipe);
    if (!p || p->isStand())
        return;
    const QList<Chord> chords = chordsOf(*p);
    if (chord < 0 || chord >= chords.size())
        return;
    const Chord &c = chords[chord];
    double t = 0, d = 0;
    QPointF face;
    if (isTower(*p)) {
        t = c.alongAt(f.z);
        int was = 0;
        QPointF before;
        sideOf(f, *p, &was, &before);
        face = faceToward(c, before);
        if (nextFace && !c.faces.isEmpty())
            face = c.faces[(c.faces.indexOf(face) + 1) % c.faces.size()];
    } else {
        t = nearestOn(f.pos, flat(c.a), flat(c.b), &d);
    }
    hold(f, {p->uuid, chord, t, face});
}

QVariantMap Plan::hangingInView(const QString &view, double u, double v, double tolerance, bool behind) const {
    Hold h;
    if (!holdInView(view, QPointF(u, v), tolerance, behind, QVector3D(), QString(), &h))
        return {};
    QVariantMap out = describeHold(h);
    if (out.contains(QStringLiteral("x"))) {
        const QPointF at = project(view, QVector3D(out.value(QStringLiteral("x")).toFloat(), out.value(QStringLiteral("y")).toFloat(),
                                                   out.value(QStringLiteral("z")).toFloat()));
        out.insert(QStringLiteral("u"), at.x());
        out.insert(QStringLiteral("v"), at.y());
        // The whole chord, to show which.
        const Chord c = chordsOf(*pipe(h.pipe)).value(h.chord);
        out.insert(QStringLiteral("line"), QVariantList{project(view, c.a), project(view, c.b)});
    }
    return out;
}

bool Plan::holdAt(const QString &uuid, const QVector3D &at, const QVector3D &toward, bool behind, Hold *h) const {
    const Pipe *p = pipe(uuid);
    if (!p || p->isCorner() || !isVisible(*p))
        return false;
    if (p->isStand()) {
        *h = {uuid, 0, 0, {}};
        return true;
    }
    const QList<Chord> chords = chordsOf(*p);
    struct Near { int chord; double t, distance; };
    QList<Near> near;
    for (int i = 0; i < chords.size(); ++i) {
        const QVector3D run = chords[i].b - chords[i].a;
        const double t = std::clamp(double(QVector3D::dotProduct(at - chords[i].a, run) / run.lengthSquared()), 0.0, 1.0);
        near.append({i, t, double((at - chords[i].at(t)).length())});
    }
    if (near.isEmpty())
        return false;
    std::stable_sort(near.begin(), near.end(), [](const Near &a, const Near &b) { return a.distance < b.distance - 0.5; });
    Near on = near.first();
    if (behind) {
        // The nearest of those farther from the eye.
        const double front = QVector3D::dotProduct(chords[on.chord].at(on.t), toward);
        for (const Near &n : std::as_const(near))
            if (QVector3D::dotProduct(chords[n.chord].at(n.t), toward) < front - 10) {
                on = n;
                break;
            }
    }
    *h = {uuid, on.chord, on.t, faceToward(chords[on.chord], flat(toward))};
    return true;
}

QVariantMap Plan::hangingAt(const QString &uuid, const QVector3D &at, const QVector3D &toward, bool behind) const {
    Hold h;
    return holdAt(uuid, at, toward, behind, &h) ? describeHold(h) : QVariantMap();
}

QString Plan::addHeld(const QString &type, const QString &mode, const Hold &h) {
    // As a click on the plan adds it, then held where it was pointed: one step to undo.
    const Pipe *p = pipe(h.pipe);
    if (!p)
        return {};
    const QString uuid = addFixture(type, mode, p->a.x(), p->a.y());
    for (Fixture &f : m_fixtures)
        if (f.uuid == uuid) {
            f.pipe.clear();
            f.standing = false;
            f.rotation = f.tilt = f.roll = 0;
            hold(f, h);
            commit();
            break;
        }
    return uuid;
}

QString Plan::addFixtureInView(const QString &view, const QString &type, const QString &mode, double u, double v, double tolerance,
                               bool behind) {
    Hold h;
    if (holdInView(view, QPointF(u, v), tolerance, behind, QVector3D(), QString(), &h))
        return addHeld(type, mode, h);
    // Clicked on the floor: put down there, on the view's middle line.
    if (!isElevation(view) || std::abs(v) > tolerance)
        return {};
    const QVector3D right = viewAxes(view).right;
    return addFixture(type, mode, right.x() * u, right.y() * u);
}

QString Plan::addFixtureAt(const QString &type, const QString &mode, const QString &pipe, const QVector3D &at, const QVector3D &toward,
                           bool behind) {
    Hold h;
    return holdAt(pipe, at, toward, behind, &h) ? addHeld(type, mode, h) : QString();
}

void Plan::backToStart(Fixture &f) const {
    const auto it = m_moveFixture.constFind(f.uuid);
    if (it != m_moveFixture.constEnd())
        f = *it;
}

void Plan::dragSelectionInView(const QString &view, double du, double dv, double u, double v, double tolerance, bool behind) {
    if (!m_moving)
        return;
    int loose = 0;
    for (Fixture &f : m_fixtures)
        if (m_moveStart.contains(f.uuid)) {
            backToStart(f); // held somewhere a moment ago, perhaps
            loose += m_selection.contains(f.uuid) && !m_moveStart.contains(f.pipe);
        }
    m_held.clear();
    m_lifted = false;
    moveSelectionInView(view, du, dv);
    const ViewAxes axes = viewAxes(view);
    for (Fixture &f : m_fixtures) {
        const auto start = m_moveFixture.constFind(f.uuid);
        if (!m_selection.contains(f.uuid) || start == m_moveFixture.constEnd() || m_moveStart.contains(start->pipe))
            continue;
        const QVector3D from(float(start->pos.x()), float(start->pos.y()), float(start->z));
        const QPointF mine = project(view, from + axes.right * float(du) + axes.up * float(dv));
        // Up or down the tower it is on: on the same chord and side.
        if (const Pipe *tower = pipe(start->pipe); tolerance > 0 && !behind && tower && isTower(*tower) && std::abs(du) <= tolerance) {
            f = *start;
            f.z += dv;
            slideOnTower(f, *tower);
            m_held.insert(f.uuid);
            continue;
        }
        Hold h;
        // One alone goes where the pointer is; several, each where it comes to.
        const bool on = (loose == 1 && holdInView(view, QPointF(u, v), tolerance, behind, from, start->pipe, &h))
                        || holdInView(view, mine, tolerance, behind, from, start->pipe, &h);
        const Pipe *p = on ? pipe(h.pipe) : nullptr;
        if (p && !p->isStand()) {
            // As far along as the fixture itself, not where it was grabbed.
            const Chord c = chordsOf(*p).value(h.chord);
            const QPointF a = project(view, c.a), b = project(view, c.b);
            double d = 0;
            if (QLineF(a, b).length() >= 1)
                h.t = nearestOn(mine, a, b, &d);
        }
        const Fixture moved = f;
        f = *start;
        if (on) {
            hold(f, h);
            m_held.insert(f.uuid);
        } else {
            if (moved.pipe != start->pipe)
                offTower(f);
            f.pos = moved.pos;
            f.z = moved.z;
            f.pipe = moved.pipe;
        }
    }
    ++m_revision;
    emit changed();
}

bool Plan::holdSelectionAt(const QString &uuid, const QVector3D &at, const QVector3D &toward, bool behind) {
    if (!m_moving)
        return false;
    m_held.clear();
    Hold h;
    const Pipe *p = pipe(uuid);
    Fixture *alone = nullptr;
    int n = 0;
    for (Fixture &f : m_fixtures)
        if (m_moveStart.contains(f.uuid)) {
            backToStart(f);
            alone = &f;
            ++n;
        }
    // One fixture alone, onto a tower: anywhere else a drag in 3D goes across, as ever.
    if (n != 1 || m_moveStart.size() != 1 || !p || !isTower(*p) || !holdAt(uuid, at, toward, behind, &h))
        return false;
    hold(*alone, h);
    m_held.insert(alone->uuid);
    ++m_revision;
    emit changed();
    return true;
}
