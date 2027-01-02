#pragma once

#include <QList>
#include <algorithm>
#include <QPair>
#include <QString>
#include <QVector3D>

// A truss series from a maker's catalogue: its section, and the straight
// lengths it is sold in with their weights.
struct TrussModel {
    enum Shape { Tube, Ladder, Triangle, Square, Rectangle };
    struct Section {
        double length; // mm
        double weight; // kg
        int traverses = 0; // cross tubes on an open bottom face, ends included (0: by the pitch)
    };
    // A corner block: legs from a node, `angle` apart (90 for a T or a cross).
    struct Corner {
        double angle; // between two legs, degrees
        int ways;     // 2 legs, 3 (a T) or 4 (a cross)
        double leg;   // node to the end of a leg, mm
        double weight;
    };

    QString id;     // stable, saved in plans: "asd-sz290"
    QString maker;  // "ASD"
    QString series; // "SZ 290"
    Shape shape = Square;
    double width = 290;  // outer, across the run, mm
    double height = 290; // outer, mm
    // How two pieces join, on every chord: what one joint takes, and what it
    // looks like (a conical hub inside with its pins across the chord, or a
    // cast fork at each end with a pin through it).
    struct Coupling {
        enum Kind { Conical, Fork };
        Kind kind = Conical;
        QString kit;          // "MZ 290: 4 hubs, 8 pins, 8 clips", in English; empty when unknown
        int kitChords = 0;    // when set, the kit reads %1 chords, %2 twice that
        double weight = 0;    // kg a joint, 0 when not published
        double sleeve = 30;   // the receiver (or fork) each side of the joint, mm
        double sleeveDiameter = 0; // 0: the chord's, 6 mm over
        double pin = 12;      // pin diameter, mm
        double pinAt = 22;    // from the joint, each side; 0 for one pin on it
    };
    double chord = 50;   // main tube diameter, mm
    double brace = 0;    // diagonal tube diameter, mm (0: 0.45 × chord)
    double rung = 0;     // cross tube diameter, mm (0: 0.4 × chord)
    double pitch = 0;    // one diagonal per this length along a face, mm (0: the width)
    // What its maker's load tables allow (kN·m, kN): 0 where not published.
    double allowMoment = 0;
    double allowShear = 0;
    // A triangle with no diagonals on its bottom face, only cross tubes
    // (`traverses` a section, ends included), its faces laced from the top chord down.
    bool openBottom = false;
    Coupling coupling;
    QList<Section> sections;
    QList<Corner> corners;

    double braceDiameter() const { return brace > 0 ? brace : chord * 0.45; }
    double rungDiameter() const { return rung > 0 ? rung : chord * 0.4; }
    double lacingPitch() const { return pitch > 0 ? pitch : shape == Ladder ? std::max(250.0, width) : width; }
    // Where an open bottom face has its cross tubes inside a piece of `length`, mm from its start.
    QList<double> traversesIn(double length) const;
    // The kit a joint takes, in the language shown (`translate` is the
    // caller's tr), or empty.
    template <typename Tr> QString kitText(Tr translate) const {
        if (coupling.kit.isEmpty())
            return {};
        const QString text = translate(coupling.kit.toUtf8().constData());
        return coupling.kitChords > 0 ? text.arg(coupling.kitChords).arg(2 * coupling.kitChords) : text;
    }
    QString label() const { return maker + QLatin1Char(' ') + series; }
    // The straight lengths that make up `length`, longest first, the fewest
    // pieces that come within 5 mm of it; empty when nothing comes close
    // enough, and then `built` says the nearest shorter run.
    QList<Section> split(double length, double *built = nullptr) const;
    // The tube centres across the run (y) and up from the bottom (z), mm.
    QList<QPair<double, double>> chords() const;
    // The pieces of a run: `parts` when they were laid one by one and still
    // add up to it, else split().
    QList<Section> pieces(double length, const QList<double> &parts, double *built = nullptr) const;
    // Where the pieces of a run of `length` meet, ends included, mm along it.
    QList<double> joints(double length, const QList<double> &parts = {}) const;
    // Every tube of a run in 3D, as the plan draws it: chords, the diagonals of
    // its faces, a rung at each node, a frame and couplers at each joint. In mm,
    // x along the run from its start, y across, z up from the trim.
    struct Bar {
        QVector3D a, b;
        float diameter;
    };
    QList<Bar> bars(double length, const QList<double> &parts = {}, bool startPlate = true) const;
    // A mitred corner's leg: its tubes cut where x < x0 + slope · y, so each
    // ends on the plane it shares with the other leg.
    static QList<Bar> clipped(const QList<Bar> &bars, double x0, double slope);
    // A run as `bars`, cut as `clipped`; at the cut of a corner's leg (no plate
    // at its start), the frame round the section that closes the corner: its
    // posts and rungs on that plane, as a corner block has.
    QList<Bar> mitred(double length, const QList<double> &parts, bool startPlate, double x0, double slope) const;

    const Corner *corner(double angle, int ways) const;
    // How far out from the node of a corner its legs start clear of each other, mm.
    double hubOffset(double angle, int ways) const;

    static const QList<TrussModel> &catalogue();
    static const TrussModel *find(const QString &id);
};

// A bar clamped under a truss's chord or a pipe to hang fixtures lower, one
// under the other: a stem with crossbars (a T), or a ladder on two clamps (an
// H). Or the H's elements standing on a rolling base. Built of modules, so sold by length. Measures are down from the middle
// of the tube it is clamped on, mm.
struct HangingBar {
    QString id;     // stable, saved in plans: "asd-bar-t"
    QString maker;
    QString series; // "T"
    int stems = 1;
    double width = 500;  // a T's crossbars, end to end; an H's stems, apart
    double top = 40;     // where its stems start
    double head = 40;    // what it has over the lengths it is sold in: its stems end at head + length
    double firstRung = 440;
    double pitch = 500;  // from a crossbar to the next; 0: one crossbar alone, at its foot (telescopic)
    double maxKg = 100;  // what its maker lets it carry
    double ratedTo = 0;  // up to this length, when its maker makes none longer
    QList<double> lengths;
    bool telescopic() const { return pitch <= 0; }
    // On a base with castors instead of clamped: its elements stand on it, each
    // with its crossbar near its top. `head` is then how high they start.
    bool rolls = false;
    double module = 0;   // when set, a ladder of as many of these as wanted, up to its longest length

    QString label() const { return maker + QLatin1Char(' ') + series; }
    // Its crossbars, down from the tube it hangs on, or up from the floor it rolls on.
    QList<double> rungs(double length) const;
    static const QList<HangingBar> &all();
    static const HangingBar *find(const QString &id);
};
