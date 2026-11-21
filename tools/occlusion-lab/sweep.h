#pragma once

#include "lab.h"

#include <QString>
#include <QStringList>

namespace occlusion {

// Covers each region of uncovered images by known fractions and records how
// each method scores it and how far the region's blendshapes move from their
// uncovered values. Coverings are pasted rectangles, sliding in from the top,
// bottom, image-left or image-right, textured with a real hand (the person's
// hand_mouth image), real fabric (their beanie image) or a flat grey. The
// coverage is the exact fraction of the region's pixels (from the uncovered
// image's landmarks) under the rectangle.
struct SweepOptions {
    QString dataset;
    QString csv;               // one row per covered image
    QStringList persons;       // empty: all
    QStringList bases{"clean", "smile", "surprised", "eyes_closed"};
    int step = 10;             // coverage step, percent
    QString examples;          // if set, write a few composited images here
    bool no_methods = false;   // skip the occlusion methods (much faster)
    // If set: one row per region blendshape per covered image, with its error
    // and how far it moves when the image is mirrored, rotated, shifted or
    // zoomed (the self-consistency check).
    QString consistency_csv;
};

int runSweep(Lab& lab, const SweepOptions& options);

} // namespace occlusion
