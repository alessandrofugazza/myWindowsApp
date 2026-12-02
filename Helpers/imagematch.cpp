#include "imagematch.h"

#include <QVector>
#include <algorithm>
#include <cstdlib>
#include <cmath>

namespace {

struct Gray
{
    int width = 0;
    int height = 0;
    QVector<float> pixels;

    float at(int x, int y) const { return pixels[y * width + x]; }
};

Gray toGray(const QImage &source)
{
    const QImage image = source.convertToFormat(QImage::Format_Grayscale8);
    Gray gray;
    gray.width = image.width();
    gray.height = image.height();
    gray.pixels.resize(gray.width * gray.height);
    for (int y = 0; y < gray.height; ++y)
    {
        const uchar *line = image.constScanLine(y);
        for (int x = 0; x < gray.width; ++x)
            gray.pixels[y * gray.width + x] = line[x];
    }
    return gray;
}

Gray shrink(const Gray &source, int factor)
{
    Gray result;
    result.width = source.width / factor;
    result.height = source.height / factor;
    result.pixels.resize(result.width * result.height);
    for (int y = 0; y < result.height; ++y)
        for (int x = 0; x < result.width; ++x)
        {
            float sum = 0;
            for (int dy = 0; dy < factor; ++dy)
                for (int dx = 0; dx < factor; ++dx)
                    sum += source.at(x * factor + dx, y * factor + dy);
            result.pixels[y * result.width + x] = sum / (factor * factor);
        }
    return result;
}

struct Template
{
    const Gray *gray;
    double mean = 0;
    double deviation = 0;
};

Template prepare(const Gray &gray)
{
    Template result{&gray};
    const int count = gray.pixels.size();
    double sum = 0;
    double squares = 0;
    for (float value : gray.pixels)
    {
        sum += value;
        squares += double(value) * value;
    }
    result.mean = sum / count;
    result.deviation = std::sqrt(std::max(0.0, squares / count - result.mean * result.mean));
    return result;
}

double correlation(const Gray &image, const Template &needle, int left, int top)
{
    const Gray &t = *needle.gray;
    const int count = t.width * t.height;
    double sum = 0;
    double squares = 0;
    double product = 0;
    for (int y = 0; y < t.height; ++y)
    {
        const float *imageLine = &image.pixels[(top + y) * image.width + left];
        const float *needleLine = &t.pixels[y * t.width];
        for (int x = 0; x < t.width; ++x)
        {
            const double value = imageLine[x];
            sum += value;
            squares += value * value;
            product += value * needleLine[x];
        }
    }
    const double mean = sum / count;
    const double deviation = std::sqrt(std::max(0.0, squares / count - mean * mean));
    if (deviation < 1e-6)
        return -1;
    return (product / count - mean * needle.mean) / (deviation * needle.deviation);
}

} // namespace

std::optional<ImageMatch> findImage(const QImage &haystack, const QImage &needle, double minimumScore)
{
    if (haystack.isNull() || needle.isNull() || needle.width() < 16 || needle.height() < 16
        || needle.width() > haystack.width() || needle.height() > haystack.height())
        return std::nullopt;

    const Gray image = toGray(haystack);
    const Gray target = toGray(needle);
    const Template fullNeedle = prepare(target);
    if (fullNeedle.deviation < 1e-6)
        return std::nullopt;

    const int factor = std::min(needle.width(), needle.height()) >= 96 ? 8 : 4;
    const Gray smallImage = shrink(image, factor);
    const Gray smallTarget = shrink(target, factor);
    const Template coarseNeedle = prepare(smallTarget);
    if (smallTarget.width < 4 || smallTarget.height < 4 || coarseNeedle.deviation < 1e-6)
        return std::nullopt;

    struct Candidate
    {
        double score;
        int x;
        int y;
    };
    QVector<Candidate> candidates;
    for (int y = 0; y + smallTarget.height <= smallImage.height; ++y)
        for (int x = 0; x + smallTarget.width <= smallImage.width; ++x)
        {
            const double score = correlation(smallImage, coarseNeedle, x, y);
            if (score >= minimumScore - 0.35)
                candidates.append({score, x, y});
        }
    std::sort(candidates.begin(), candidates.end(),
              [](const Candidate &a, const Candidate &b) { return a.score > b.score; });

    QVector<Candidate> selected;
    for (const Candidate &candidate : std::as_const(candidates))
    {
        bool distinct = true;
        for (const Candidate &other : std::as_const(selected))
            if (std::abs(other.x - candidate.x) < smallTarget.width / 2
                && std::abs(other.y - candidate.y) < smallTarget.height / 2)
                distinct = false;
        if (!distinct)
            continue;
        selected.append(candidate);
        if (selected.size() == 6)
            break;
    }

    const auto inside = [&](int x, int y) {
        return x >= 0 && y >= 0 && x + target.width <= image.width && y + target.height <= image.height;
    };
    double refined = -2;
    QPoint position;
    for (const Candidate &candidate : std::as_const(selected))
    {
        const int centerX = candidate.x * factor;
        const int centerY = candidate.y * factor;
        double localBest = -2;
        int localX = centerX;
        int localY = centerY;
        for (int y = centerY - factor; y <= centerY + factor; y += 2)
            for (int x = centerX - factor; x <= centerX + factor; x += 2)
            {
                if (!inside(x, y))
                    continue;
                const double score = correlation(image, fullNeedle, x, y);
                if (score > localBest)
                {
                    localBest = score;
                    localX = x;
                    localY = y;
                }
            }
        for (int y = localY - 1; y <= localY + 1; ++y)
            for (int x = localX - 1; x <= localX + 1; ++x)
            {
                if (!inside(x, y))
                    continue;
                const double score = correlation(image, fullNeedle, x, y);
                if (score > refined)
                {
                    refined = score;
                    position = QPoint(x, y);
                }
            }
    }
    if (refined < minimumScore)
        return std::nullopt;
    return ImageMatch{position, refined};
}
