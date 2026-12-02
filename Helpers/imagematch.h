#ifndef IMAGEMATCH_H
#define IMAGEMATCH_H

#include <QImage>
#include <QPoint>
#include <optional>

struct ImageMatch
{
    QPoint topLeft;
    double score;
};

// Finds the best normalized-cross-correlation position of needle inside haystack.
// Returns nothing when the best score is below minimumScore.
std::optional<ImageMatch> findImage(const QImage &haystack, const QImage &needle, double minimumScore = 0.8);

#endif // IMAGEMATCH_H
