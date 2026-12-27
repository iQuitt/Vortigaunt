// Copyright (C) 2026 iQuit (https://github.com/iQuitt) 
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#include "HudIcon.h"

#include "core/SpriteLoader.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QPainter>
#include <QPainterPath>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>

namespace
{

// panel greys
constexpr int kStripeDark = 21;
constexpr int kStripeLight = 29;
constexpr int kTopEdge = 15;
constexpr int kBottomEdge = 19;
constexpr int kOutline = 8;         // the dark line about the weapon
constexpr int kLabelGrey = 157;     // a slot's name, not selected
constexpr int kWeaponLow = 70;      // weapon grey range
constexpr int kWeaponHigh = 236;
constexpr float kSelectedGain = 1.1f;
constexpr int kGlow = 210;          // the selected one's halo at its brightest
constexpr int kDeathLow = 90;       // kill icon grey range
constexpr int kDeathHigh = 235;
constexpr int kDrawn = 24;          // a sheet pixel brighter than this is in use
// 640hud glyph coverage (0-f), 8 rows; missing glyphs built from parts
struct Letter
{
    char ch;
    int advance;
    const char* rows;
};
constexpr Letter kLetters[] = {
    { '-', 7, "0 0 0 03ffffb 07ffff8 0 0 0" },
    { '.', 4, "0 0 0 0 0 0 0af6 0ef3" },
    { '0', 9, "09fffffc 2fd889fd 7fa004fc 09f6007f9 0df000af6 0fd000df 05ff99afd 03ffffff7" },
    { '1', 6, "006d7 07ff6 02adf2 000ff 005fe 007fb 000bf7 000ef4" },
    { '2', 9, "09fffffc 08d889fd 000004fc 00086bff3 00dffff8 0fd4 05ff98886 03ffffff9" },
    { '3', 9, "09fffffc 088889fd 000004fc 00488bfa 00cfffd 000000df 06888afd 07ffffff7" },
    { '4', 9, "000bdd 00afff 05fffd 00ffffa 0efedf6 8ffeffe 0dfffffd 00008fd" },
    { '5', 9, "07efffff 0df98988 2fc 06feccc9 00bdddff 000000ee 009999afc 03fffffe5" },
    { '6', 9, "09fffffc 2fd88884 7fa 09f98883 0dffffd2 0fd000df 05ff99afd 03ffffff7" },
    { '7', 9, "0cccccc9 0ffffffa 000005fc 000009f6 0003fa 0006f6 000af3 000df" },
    { '8', 9, "09fffffc 2fd889fd 7fa004fc 08fd77ef3 0cfffffd 0fd000df 05ff99afd 03ffffff7" },
    { '9', 9, "09fffffc 2fd889fd 7fa004fc 09f6007f9 07fffffff6 000000df 088888afd 09ffffff7" },
    { 'A', 8, "002ddb 00affd 02ffff 009ffff 00ff9ff 08ffcff 00ffffff5 08fe00ff4" },
    { 'B', 9, "0cccccc4 0ffffff8 48600cf8 08fd77ef3 0cfffffd 0ff005fb 02ff77cf9 06ffffff4" },
    { 'C', 9, "03dfffff6 0af98888 0ff 00fc 06fa 00ff2 00cfb9999 00afffffd" },
    { 'D', 9, "07fffffd 058888ee 0bd002fd 00fc006f9 06fa009f6 08f700cf 00cfb99ff 00efffff8" },
    { 'E', 9, "09cccccc 0cfffffe 044 05fe88 08fffb 0bf743 00ff98886 02ffffff9" },
    { 'F', 8, "0cccccc9 0ffffffa 243 08fc76 0cfff8 0ff54 02fd 06fa" },
    { 'G', 9, "08ccccc6 6ffffff7 9f9 0bf77777 0ffdfffc 4fd349f8 06fd77df4 07ffffff" },
    { 'H', 9, "0cc003c9 0fe007fa 6fc00af7 08fb77df4 0cffffff 0ff547fc 02fd007f9 06fa00af6" },
    { 'I', 4, "06d7 09f6 0df2 00ff 05fe 07fb 00bf7 00ef4" },
    { 'J', 9, "000003c9 000007fa 000004fc 0000007f9 000000af6 0fd000df 05ff99afd 03ffffff7" },
    { 'K', 9, "00aa008 05fc0ae 07f7bed 00bfeec3 00ffed6 04fdcec4 006f907cc 00af8005d" },
    { 'L', 8, "0bb 2fb 8f8 0bf4 0ff 4ff 07ff885 09ffff9" },
    { 'M', 10, "03dd0008da 06ff602ff9 09ff80cff6 00cffa6fff2 00fffedfff 04fdfffefc 008f9fffbfa 00af7efbaf7" },
    { 'N', 9, "09c800cc 0dfe03fc 0fff58fa 04fffaaf5 08ffffff3 0bf7ffff 00ef2bffc 00fe05ff7" },
    { 'O', 9, "09fffffc 2fd889fd 7fa004fc 09f6007f9 0df000af6 0fd000df 05ff99afd 03ffffff7" },
    { 'P', 9, "00dddddc4 03ffffff5 05a600ff4 00bf856ff 00ffffffa 02fd6664 006fb 009f7" },
    { 'Q', 9, "09fffffc 2fd889fd 7fa004fc 09f6007f9 0df000af6 0fd04adf 05ff9cffd 03fffffff9" },
    { 'R', 9, "06dddddb 08ffffff 09a002fe 00ff449fa 04ffffff4 08fb66ff2 00cf500ff 00ef003fd" },
    { 'S', 9, "07efffff 0df98988 2fc 06feccc9 00bdddff 000000ee 009999afc 03fffffe5" },
    { 'T', 8, "0cccccc9 0ffffffa 000bf8 0000ff 0002ff 0004fa 00006f5 0000bf5" },
    { 'U', 9, "0cc003c9 0fe007fa 7fa004fc 09f6007f9 0df000af6 0fd000df 05ff99afd 03ffffff7" },
    { 'V', 9, "0aa2006a6 2ff502ff8 0ff70eff3 00ffa4fff 00ffffff4 006ffff9 0000fff9 0000ffa4" },
    { 'W', 9, "0c70009a 0fb002ef 5fd000ff 09f6005fb 0fd3bc9f8 0fcbfebf4 40fffbdff2 00ef808fb" },
    { 'X', 9, "0df302ee5 09fa0cf8 01efcf8 00bfee3 00cfee3 05fdcec4 09f7007fa 0df2003ec" },
    { 'Y', 8, "0df32ee5 09f8cf8 07fffb 000efe 000df5 000ed 0005fc 0007f9" },
    { 'Z', 9, "09cccccc 0cfffffe 000005fe 00004fd2 0004fc2 004fc2 02ff98886 02ffffff9" },
};
// kerning pairs
struct LetterPair
{
    const char* pair;
    int change;
};
constexpr LetterPair kPairs[] = { { "AN", 1 }, { "C4", 1 }, { "DA", 1 }, { "EC", -1 }, { "EE", -1 }, { "HE", 1 }, { "LA", 1 }, { "LE", -1 }, { "MA", 1 }, { "RY", 1 }, { "SK", -1 } };
constexpr int kSpace = 3;
constexpr int kLean[] = { 2, 2, 2, 1, 1, 1, 0, 0 };  // italic lean per row
constexpr int kNameLeft = 10, kNameTop = 33;

// the name's coverage and its box
std::vector<float> nameCover(const QString& label, QRect& box)
{
    const int w = hudicon::kCellWidth;
    std::vector<float> cover(w * hudicon::kCellHeight, 0.0f);
    box = QRect();
    int pen = kNameLeft;
    for (qsizetype i = 0; i < label.size(); ++i)
    {
        const char ch = label[i].toUpper().toLatin1();
        const Letter* letter = std::find_if(std::begin(kLetters), std::end(kLetters), [ch](const Letter& l) { return l.ch == ch; });
        if (letter == std::end(kLetters))
        {
            pen += kSpace;
            continue;
        }
        int row = 0, column = 0;
        for (const char* p = letter->rows; *p; ++p)
        {
            if (*p == ' ')
            {
                ++row;
                column = 0;
                continue;
            }
            const int x = pen - 1 + kLean[row] + column++;
            const float v = (*p <= '9' ? *p - '0' : *p - 'a' + 10) / 15.0f;
            if (v <= 0 || x < 0 || x >= w) continue;
            float& pixel = cover[(kNameTop + row) * w + x];
            pixel = std::max(pixel, v);
            box |= QRect(x, kNameTop + row, 1, 1);
        }
        pen += letter->advance;
        if (i + 1 < label.size())
        {
            const char next = label[i + 1].toUpper().toLatin1();
            for (const LetterPair& pair : kPairs)
                if (pair.pair[0] == ch && pair.pair[1] == next) pen += pair.change;
        }
    }
    return cover;
}
// the weapon's area in a cell
constexpr int kWeaponLeft = 6, kWeaponRight = 167, kWeaponTop = 2, kWeaponBottom = 42;

int grey(QRgb c)
{
    return (qRed(c) * 299 + qGreen(c) * 587 + qBlue(c) * 114) / 1000;
}

// the striped panel with rounded corners
std::vector<float> panel()
{
    QImage shape(hudicon::kCellWidth, hudicon::kCellHeight, QImage::Format_Grayscale8);
    shape.fill(0);
    QPainter painter(&shape);
    painter.setRenderHint(QPainter::Antialiasing);
    QPainterPath path;
    path.addRoundedRect(QRectF(0, 0, hudicon::kCellWidth, hudicon::kCellHeight), 3.0, 3.0);
    painter.fillPath(path, QColor(255, 255, 255));
    painter.end();
    std::vector<float> values(hudicon::kCellWidth * hudicon::kCellHeight);
    for (int y = 0; y < hudicon::kCellHeight; ++y)
    {
        const int stripe = y == 0 ? kTopEdge : y == hudicon::kCellHeight - 1 ? kBottomEdge : (y % 2 ? kStripeDark : kStripeLight);
        for (int x = 0; x < hudicon::kCellWidth; ++x)
            values[y * hudicon::kCellWidth + x] = stripe * shape.pixelColor(x, y).red() / 255.0f;
    }
    return values;
}

// box blur for the halo
std::vector<float> blurred(std::vector<float> values, int radius, int passes)
{
    const int w = hudicon::kCellWidth, h = hudicon::kCellHeight;
    std::vector<float> next(values.size());
    for (int pass = 0; pass < passes; ++pass)
    {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                float sum = 0;
                int count = 0;
                for (int k = -radius; k <= radius; ++k)
                    if (x + k >= 0 && x + k < w)
                    {
                        sum += values[y * w + x + k];
                        count++;
                    }
                next[y * w + x] = sum / count;
            }
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                float sum = 0;
                int count = 0;
                for (int k = -radius; k <= radius; ++k)
                    if (y + k >= 0 && y + k < h)
                    {
                        sum += next[(y + k) * w + x];
                        count++;
                    }
                values[y * w + x] = sum / count;
            }
    }
    return values;
}

}  // namespace

namespace hudicon
{

QImage Separate(const QImage& overBlack, const QImage& overWhite)
{
    const QImage black = overBlack.convertToFormat(QImage::Format_RGB32), white = overWhite.convertToFormat(QImage::Format_RGB32);
    if (black.size() != white.size() || black.isNull()) return {};
    QImage weapon(black.size(), QImage::Format_ARGB32);
    QRect bounds;
    for (int y = 0; y < black.height(); ++y)
    {
        const QRgb* b = reinterpret_cast<const QRgb*>(black.constScanLine(y));
        const QRgb* w = reinterpret_cast<const QRgb*>(white.constScanLine(y));
        QRgb* out = reinterpret_cast<QRgb*>(weapon.scanLine(y));
        for (int x = 0; x < black.width(); ++x)
        {
            // coverage from the black and white renders
            const int uncovered = std::clamp(((qRed(w[x]) - qRed(b[x])) + (qGreen(w[x]) - qGreen(b[x])) + (qBlue(w[x]) - qBlue(b[x]))) / 3, 0, 255);
            const int alpha = 255 - uncovered;
            if (alpha < 4)
            {
                out[x] = qRgba(0, 0, 0, 0);
                continue;
            }
            auto unmix = [alpha](int c) { return std::clamp(c * 255 / alpha, 0, 255); };
            out[x] = qRgba(unmix(qRed(b[x])), unmix(qGreen(b[x])), unmix(qBlue(b[x])), alpha);
            bounds |= QRect(x, y, 1, 1);
        }
    }
    return bounds.isEmpty() ? QImage() : weapon.copy(bounds);
}

QImage Level(const QImage& weapon)
{
    // the turn with the tightest bounding box
    std::vector<QPointF> points;
    for (int y = 0; y < weapon.height(); y += 2)
        for (int x = 0; x < weapon.width(); x += 2)
            if (qAlpha(weapon.pixel(x, y)) > 128) points.emplace_back(x, y);
    if (points.size() < 2) return weapon;
    std::vector<std::pair<double, double>> areas;  // turn, area
    for (double turn = -45.0; turn <= 45.0; turn += 0.5)
    {
        const double c = std::cos(turn * 3.14159265358979 / 180.0), s = std::sin(turn * 3.14159265358979 / 180.0);
        double lowX = 1e9, highX = -1e9, lowY = 1e9, highY = -1e9;
        for (const QPointF& p : points)
        {
            const double x = p.x() * c - p.y() * s, y = p.x() * s + p.y() * c;
            lowX = std::min(lowX, x);
            highX = std::max(highX, x);
            lowY = std::min(lowY, y);
            highY = std::max(highY, y);
        }
        areas.emplace_back(turn, (highX - lowX) * (highY - lowY));
    }
    // prefer the straightest of the near-tightest turns
    double least = areas.front().second;
    for (const auto& [turn, area] : areas) least = std::min(least, area);
    double angle = 45.0;
    for (const auto& [turn, area] : areas)
        if (area <= least * 1.03 && std::abs(turn) < std::abs(angle)) angle = turn;
    angle = -angle;
    if (std::abs(angle) < 0.5) return weapon;
    const QImage turned = weapon.convertToFormat(QImage::Format_ARGB32_Premultiplied)
                              .transformed(QTransform().rotate(-angle), Qt::SmoothTransformation)
                              .convertToFormat(QImage::Format_ARGB32);
    QRect bounds;
    for (int y = 0; y < turned.height(); ++y)
        for (int x = 0; x < turned.width(); ++x)
            if (qAlpha(turned.pixel(x, y)) >= 4) bounds |= QRect(x, y, 1, 1);
    return bounds.isEmpty() ? weapon : turned.copy(bounds);
}

bool MuzzleLeft(const QImage& weapon)
{
    // coverage at each end
    auto thickness = [&](int from, int to) {
        double covered = 0;
        for (int x = from; x < to; ++x)
            for (int y = 0; y < weapon.height(); ++y) covered += qAlpha(weapon.pixel(x, y)) > 128 ? 1 : 0;
        return covered / std::max(1, to - from);
    };
    const int end = std::max(1, weapon.width() / 6);
    return thickness(0, end) <= thickness(weapon.width() - end, weapon.width());
}

QImage MakeCell(const QImage& weapon, const HudIconLook& look, bool selected)
{
    const int w = kCellWidth, h = kCellHeight;
    std::vector<float> value = panel();
    std::vector<float> cover(w * h, 0.0f), shade(w * h, 0.0f);
    QRect nameBox;
    const std::vector<float> name = nameCover(look.label, nameBox);
    nameBox.adjust(-1, -1, 1, 1);
    if (!weapon.isNull())
    {
        // largest fit, beside or above the name
        QImage fitted;
        int left = 0, top = 0;
        for (const int bottom : { kWeaponBottom, look.nameOverWeapon ? kWeaponBottom : nameBox.top() - 1 })
        {
            const QSize room(kWeaponRight - kWeaponLeft, bottom - kWeaponTop);
            fitted = weapon.convertToFormat(QImage::Format_ARGB32_Premultiplied)
                         .scaled(room, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                         .convertToFormat(QImage::Format_ARGB32);
            left = look.alignRight ? kWeaponRight - fitted.width() : kWeaponLeft + (room.width() - fitted.width()) / 2;
            top = kWeaponTop + (room.height() - fitted.height()) / 2;
            int over = 0;
            for (int y = std::max(nameBox.top(), top); y < std::min(nameBox.bottom() + 1, top + fitted.height()); ++y)
                for (int x = std::max(nameBox.left(), left); x < std::min(nameBox.right() + 1, left + fitted.width()); ++x)
                    over += qAlpha(fitted.pixel(x - left, y - top)) > 64 ? 1 : 0;
            if (over == 0) break;
        }

        // stretch greys to the icon range
        std::vector<int> greys;
        for (int y = 0; y < fitted.height(); ++y)
            for (int x = 0; x < fitted.width(); ++x)
                if (qAlpha(fitted.pixel(x, y)) > 128) greys.push_back(grey(fitted.pixel(x, y)));
        std::sort(greys.begin(), greys.end());
        const float low = greys.empty() ? 0 : greys[greys.size() / 20], high = greys.empty() ? 255 : greys[greys.size() * 19 / 20];
        for (int y = 0; y < fitted.height(); ++y)
            for (int x = 0; x < fitted.width(); ++x)
            {
                const QRgb c = fitted.pixel(x, y);
                const int cx = left + x, cy = top + y;
                if (cx < 0 || cy < 0 || cx >= w || cy >= h) continue;
                float g = kWeaponLow + (grey(c) - low) / std::max(high - low, 1.0f) * (kWeaponHigh - kWeaponLow);
                g = (g - 128.0f) * look.contrast + 128.0f + look.brightness;
                if (selected) g *= kSelectedGain;
                cover[cy * w + cx] = qAlpha(c) / 255.0f;
                shade[cy * w + cx] = std::clamp(g, 0.0f, 255.0f);
            }
    }

    // dark outline
    std::vector<float> ring(w * h, 0.0f);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            float most = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    if (x + dx >= 0 && y + dy >= 0 && x + dx < w && y + dy < h) most = std::max(most, cover[(y + dy) * w + x + dx]);
            ring[y * w + x] = most;
        }
    // selected halo
    if (selected)
    {
        const std::vector<float> glow = blurred(ring, 2, 3);
        for (int i = 0; i < w * h; ++i) value[i] = std::max(value[i], std::min(glow[i] * 1.6f, 1.0f) * kGlow * (value[i] > 0 ? 1.0f : 0.0f));
    }
    for (int i = 0; i < w * h; ++i)
    {
        value[i] = value[i] + (std::min(value[i], static_cast<float>(kOutline)) - value[i]) * ring[i];
        value[i] = value[i] * (1.0f - cover[i]) + shade[i] * cover[i];
    }

    // the name
    const float shadeOfName = selected ? 255.0f : kLabelGrey;
    for (int i = 0; i < w * h; ++i) value[i] += (shadeOfName - value[i]) * name[i];

    QImage cell(w, h, QImage::Format_RGB32);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const int g = std::clamp(static_cast<int>(std::lround(value[y * w + x])), 0, 255);
            cell.setPixel(x, y, qRgb(g, g, g));
        }
    return cell;
}

QImage MakeSheet(const std::vector<QImage>& cells)
{
    QImage sheet(kSheetSize, kSheetSize, QImage::Format_RGB32);
    sheet.fill(Qt::black);
    QPainter painter(&sheet);
    for (size_t i = 0; i < cells.size(); ++i) painter.drawImage(0, static_cast<int>(i) * kCellHeight, cells[i]);
    return sheet;
}

bool WriteSprite(const QImage& sheet, const std::string& path)
{
    QTemporaryDir folder;
    if (!folder.isValid()) return false;
    const QString frame = folder.filePath(QStringLiteral("sheet.png"));
    if (!sheet.save(frame)) return false;
    SpriteLoader sprite;
    return sprite.createSpriteV2(path, { frame.toStdString() }, 2, 1, { 0, 0, 0 });
}

std::vector<bool> UsedCells(const QImage& sheet)
{
    std::vector<bool> used;
    for (int top = 0; top + kCellHeight <= sheet.height(); top += kCellHeight)
    {
        int bright = 0;
        for (int y = top; y < top + kCellHeight; ++y)
            for (int x = 0; x < std::min(kCellWidth, sheet.width()); ++x) bright += grey(sheet.pixel(x, y)) > 60 ? 1 : 0;
        used.push_back(bright > 20);
    }
    return used;
}

QString HudText(const QString& spriteName, QPoint at)
{
    QString text = QStringLiteral("10\n");
    for (const char* resolution : { "320", "640" })
    {
        const QString r = QString::fromLatin1(resolution);
        text += QStringLiteral("weapon\t\t%1 %2\t%3\t%4\t%5\t%6\n").arg(r, spriteName).arg(at.x()).arg(at.y()).arg(kCellWidth).arg(kCellHeight);
        text += QStringLiteral("weapon_s\t%1 %2\t%3\t%4\t%5\t%6\n").arg(r, spriteName).arg(at.x()).arg(at.y() + kCellHeight).arg(kCellWidth).arg(kCellHeight);
        text += QStringLiteral("ammo\t\t%1 640hud7\t72\t72\t24\t24\n").arg(r);
        // those are useless ik
        text += QStringLiteral("crosshair\t%1 crosshairs\t24\t0\t24\t24\n").arg(r);
        text += QStringLiteral("autoaim\t\t%1 crosshairs\t0\t72\t24\t24\n").arg(r);
    }
    return text;
}

QImage MakeDeathIcon(const QImage& weapon, const HudIconLook& look, QSize size)
{
    QImage icon(size, QImage::Format_RGB32);
    icon.fill(Qt::black);
    if (weapon.isNull() || size.isEmpty()) return icon;
    // the game's point the muzzle at the one killed, on the right
    const QImage turned = MuzzleLeft(weapon) ? weapon.mirrored(true, false) : weapon;
    const QImage fitted = turned.convertToFormat(QImage::Format_ARGB32_Premultiplied)
                              .scaled(size - QSize(2, 2), Qt::KeepAspectRatio, Qt::SmoothTransformation)
                              .convertToFormat(QImage::Format_ARGB32);
    const int left = (size.width() - fitted.width()) / 2, top = (size.height() - fitted.height()) / 2;
    std::vector<int> greys;
    for (int y = 0; y < fitted.height(); ++y)
        for (int x = 0; x < fitted.width(); ++x)
            if (qAlpha(fitted.pixel(x, y)) > 128) greys.push_back(grey(fitted.pixel(x, y)));
    std::sort(greys.begin(), greys.end());
    const float low = greys.empty() ? 0 : greys[greys.size() / 20], high = greys.empty() ? 255 : greys[greys.size() * 19 / 20];
    for (int y = 0; y < fitted.height(); ++y)
        for (int x = 0; x < fitted.width(); ++x)
        {
            const QRgb c = fitted.pixel(x, y);
            // the game's are mid greys, bright enough to read once tinted
            float g = kDeathLow + (grey(c) - low) / std::max(high - low, 1.0f) * (kDeathHigh - kDeathLow);
            g = (g - 128.0f) * look.contrast + 128.0f + look.brightness;
            const int v = std::clamp(static_cast<int>(std::lround(g * qAlpha(c) / 255.0f)), 0, 255);
            icon.setPixel(left + x, top + y, qRgb(v, v, v));
        }
    return icon;
}

QImage PictureContent(const QImage& picture)
{
    const QImage argb = picture.convertToFormat(QImage::Format_ARGB32);
    QImage over(argb.size(), QImage::Format_RGB32);
    QRect bounds;
    for (int y = 0; y < argb.height(); ++y)
    {
        const QRgb* in = reinterpret_cast<const QRgb*>(argb.constScanLine(y));
        QRgb* out = reinterpret_cast<QRgb*>(over.scanLine(y));
        for (int x = 0; x < argb.width(); ++x)
        {
            const int a = qAlpha(in[x]);
            out[x] = qRgb(qRed(in[x]) * a / 255, qGreen(in[x]) * a / 255, qBlue(in[x]) * a / 255);
            if (grey(out[x]) > kDrawn) bounds |= QRect(x, y, 1, 1);
        }
    }
    return bounds.isEmpty() ? QImage() : over.copy(bounds);
}

QImage PictureDeathIcon(const QImage& picture, const HudIconLook& look, QSize size)
{
    QImage icon(size, QImage::Format_RGB32);
    icon.fill(Qt::black);
    const QImage content = PictureContent(picture);
    if (content.isNull() || size.isEmpty()) return icon;
    // as big as the box lets it, one pixel in from the edge
    const QSize room = size - QSize(2, 2);
    const QSize fit = content.size().scaled(room, Qt::KeepAspectRatio);
    const QImage fitted = fit == content.size() ? content
                          : content.scaled(fit, Qt::IgnoreAspectRatio, fit.width() < content.width() ? Qt::SmoothTransformation : Qt::FastTransformation);
    const int left = (size.width() - fitted.width()) / 2, top = (size.height() - fitted.height()) / 2;
    for (int y = 0; y < fitted.height(); ++y)
        for (int x = 0; x < fitted.width(); ++x)
        {
            const int g = grey(fitted.pixel(x, y));
            if (g == 0) continue;
            // black stays clear, whatever the contrast
            const float adjusted = (g - 128.0f) * look.contrast + 128.0f + look.brightness;
            const int v = std::clamp(static_cast<int>(std::lround(adjusted * std::min(1.0f, g / 16.0f))), 0, 255);
            icon.setPixel(left + x, top + y, qRgb(v, v, v));
        }
    return icon;
}

QSize DeathIconSize(QSize weapon)
{
    // a pistol or grenade is under 2.5 times as long as it is tall
    return !weapon.isEmpty() && weapon.width() < weapon.height() * 2.5 ? QSize(32, 16) : QSize(48, 16);
}

QSize PictureIconSize(QSize content)
{
    // a kill feed row is 16 tall; the width follows the picture, an even number
    if (content.isEmpty()) return QSize(32, 16);
    const int inner = (content.width() * 14 + content.height() - 1) / content.height();
    return QSize(std::clamp((inner + 3) / 2 * 2, 16, kSheetSize), 16);
}

std::vector<HudEntry> ReadHudText(const QString& path)
{
    std::vector<HudEntry> entries;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return entries;
    static const QRegularExpression space(QStringLiteral("\\s+"));
    const QString owner = QFileInfo(path).completeBaseName();
    bool first = true;
    while (!file.atEnd())
    {
        const QString line = QString::fromLatin1(file.readLine()).section(QStringLiteral("//"), 0, 0).trimmed();
        if (line.isEmpty()) continue;
        const QStringList words = line.split(space, Qt::SkipEmptyParts);
        // the first line is the count
        if (first && words.size() == 1)
        {
            first = false;
            continue;
        }
        first = false;
        if (words.size() < 7 || words[1] != QStringLiteral("640")) continue;
        bool ok[4];
        const QRect rect(words[3].toInt(&ok[0]), words[4].toInt(&ok[1]), words[5].toInt(&ok[2]), words[6].toInt(&ok[3]));
        if (ok[0] && ok[1] && ok[2] && ok[3] && !rect.isEmpty()) entries.push_back({ owner, words[0], words[2], rect, QFileInfo(path).absoluteFilePath() });
    }
    return entries;
}

void SheetPlace(const QString& sheetPath, QString& folder, QString& spriteName)
{
    const QFileInfo sheet(sheetPath);
    folder = sheet.absolutePath();
    spriteName = sheet.completeBaseName();
    // the .txt files are in sprites/ and name a sheet below it with its folders
    for (QDir up = sheet.absoluteDir();; )
    {
        if (up.dirName().compare(QStringLiteral("sprites"), Qt::CaseInsensitive) == 0)
        {
            folder = up.absolutePath();
            spriteName = up.relativeFilePath(sheet.absolutePath() + QLatin1Char('/') + sheet.completeBaseName());
            return;
        }
        if (!up.cdUp()) return;
    }
}

std::vector<HudEntry> SheetEntries(const QStringList& folders, const QString& spriteName)
{
    std::vector<HudEntry> entries;
    QStringList seen;
    for (const QString& folder : folders)
    {
        const QString clean = QDir::cleanPath(QDir(folder).absolutePath());
        if (folder.isEmpty() || seen.contains(clean, Qt::CaseInsensitive)) continue;
        seen << clean;
        for (const QFileInfo& text : QDir(clean).entryInfoList({ QStringLiteral("*.txt") }, QDir::Files))
            for (const HudEntry& entry : ReadHudText(text.absoluteFilePath()))
                if (QDir::fromNativeSeparators(entry.sprite).compare(spriteName, Qt::CaseInsensitive) == 0) entries.push_back(entry);
    }
    return entries;
}

namespace
{
// rectangles marked in a mask of the sheet
void markTaken(std::vector<uint8_t>& used, int w, int h, const std::vector<QRect>& taken)
{
    for (const QRect& rect : taken)
    {
        const QRect clipped = rect.intersected(QRect(0, 0, w, h));
        for (int y = clipped.top(); y <= clipped.bottom(); ++y)
            for (int x = clipped.left(); x <= clipped.right(); ++x) used[size_t(y) * w + x] = 1;
    }
}

QPoint roomIn(const std::vector<uint8_t>& used, int w, int h, QSize size, bool leftFirst)
{
    if (size.isEmpty() || size.width() > w || size.height() > h) return QPoint(-1, -1);
    // summed for quick box sums
    std::vector<int> sum(size_t(w + 1) * (h + 1), 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            sum[size_t(y + 1) * (w + 1) + x + 1] = used[size_t(y) * w + x] + sum[size_t(y) * (w + 1) + x + 1] + sum[size_t(y + 1) * (w + 1) + x] -
                                                   sum[size_t(y) * (w + 1) + x];
    auto clear = [&](int x, int y) {
        const int x2 = x + size.width(), y2 = y + size.height();
        return sum[size_t(y2) * (w + 1) + x2] - sum[size_t(y) * (w + 1) + x2] - sum[size_t(y2) * (w + 1) + x] + sum[size_t(y) * (w + 1) + x] == 0;
    };
    if (leftFirst)
        for (int y = 0; y + size.height() <= h; ++y)
            if (clear(0, y)) return QPoint(0, y);
    for (int y = 0; y + size.height() <= h; ++y)
        for (int x = 0; x + size.width() <= w; ++x)
            if (clear(x, y)) return QPoint(x, y);
    return QPoint(-1, -1);
}

// list files such as hud.txt name many things side by side
bool listFile(const QString& file)
{
    return file.startsWith(QStringLiteral("hud"), Qt::CaseInsensitive);
}
}

QPoint FindRoom(const QImage& sheet, const std::vector<QRect>& taken, QSize size, bool leftFirst)
{
    const int w = sheet.width(), h = sheet.height();
    std::vector<uint8_t> used(size_t(w) * h, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) used[size_t(y) * w + x] = grey(sheet.pixel(x, y)) > kDrawn ? 1 : 0;
    markTaken(used, w, h, taken);
    return roomIn(used, w, h, size, leftFirst);
}

QPoint FindRoom(QSize sheet, const std::vector<QRect>& taken, QSize size, bool leftFirst)
{
    std::vector<uint8_t> used(size_t(std::max(0, sheet.width())) * std::max(0, sheet.height()), 0);
    markTaken(used, sheet.width(), sheet.height(), taken);
    return roomIn(used, sheet.width(), sheet.height(), size, leftFirst);
}

QSize GrownSheet(QSize size, int largest)
{
    if (size.isEmpty()) return QSize();
    if (size.height() < largest) return QSize(size.width(), std::min(largest, size.height() * 2));
    if (size.width() < largest) return QSize(std::min(largest, size.width() * 2), size.height());
    return QSize();
}

std::vector<HudPiece> SheetPieces(const QImage& sheet, const std::vector<HudEntry>& entries)
{
    const int w = sheet.width(), h = sheet.height();
    std::vector<HudPiece> pieces;
    for (const HudEntry& entry : entries)
    {
        const QRect rect = entry.rect.intersected(sheet.rect());
        if (rect.isEmpty()) continue;
        HudPiece piece;
        piece.rect = rect;
        piece.entries = { entry };
        pieces.push_back(piece);
    }
    auto oneWeapon = [](const HudPiece& a, const HudPiece& b) {
        for (const HudEntry& x : a.entries)
            for (const HudEntry& y : b.entries)
                if (!listFile(x.file) && x.file.compare(y.file, Qt::CaseInsensitive) == 0) return true;
        return false;
    };
    for (bool joined = true; joined;)
    {
        joined = false;
        for (size_t a = 0; a < pieces.size() && !joined; ++a)
            for (size_t b = a + 1; b < pieces.size() && !joined; ++b)
                if (pieces[a].rect.intersects(pieces[b].rect) ||
                    (pieces[a].rect.adjusted(-1, -1, 1, 1).intersects(pieces[b].rect) && oneWeapon(pieces[a], pieces[b])))
                {
                    pieces[a].rect |= pieces[b].rect;
                    pieces[a].entries.insert(pieces[a].entries.end(), pieces[b].entries.begin(), pieces[b].entries.end());
                    pieces.erase(pieces.begin() + static_cast<std::ptrdiff_t>(b));
                    joined = true;
                }
    }
    const size_t named = pieces.size();

    // drawn pixels outside them, two apart at most as one
    std::vector<uint8_t> drawn(size_t(w) * h, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) drawn[size_t(y) * w + x] = grey(sheet.pixel(x, y)) > kDrawn ? 1 : 0;
    for (const HudPiece& piece : pieces)
        for (int y = piece.rect.top(); y <= piece.rect.bottom(); ++y)
            for (int x = piece.rect.left(); x <= piece.rect.right(); ++x) drawn[size_t(y) * w + x] = 0;
    std::vector<QRect> loose;
    std::vector<QPoint> stack;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            if (drawn[size_t(y) * w + x] != 1) continue;
            QRect box(x, y, 1, 1);
            drawn[size_t(y) * w + x] = 2;
            stack.assign(1, QPoint(x, y));
            while (!stack.empty())
            {
                const QPoint at = stack.back();
                stack.pop_back();
                box |= QRect(at, QSize(1, 1));
                for (int dy = -2; dy <= 2; ++dy)
                    for (int dx = -2; dx <= 2; ++dx)
                    {
                        const int nx = at.x() + dx, ny = at.y() + dy;
                        if (nx < 0 || ny < 0 || nx >= w || ny >= h || drawn[size_t(ny) * w + nx] != 1) continue;
                        drawn[size_t(ny) * w + nx] = 2;
                        stack.push_back(QPoint(nx, ny));
                    }
            }
            loose.push_back(box);
        }
    for (bool joined = true; joined;)
    {
        joined = false;
        for (size_t a = 0; a < loose.size() && !joined; ++a)
            for (size_t b = a + 1; b < loose.size() && !joined; ++b)
                if (loose[a].intersects(loose[b]))
                {
                    loose[a] |= loose[b];
                    loose.erase(loose.begin() + static_cast<std::ptrdiff_t>(b));
                    joined = true;
                }
    }
    for (const QRect& rect : loose)
    {
        HudPiece piece;
        piece.rect = rect;
        piece.locked = true;
        pieces.push_back(piece);
    }
    int id = 1;
    for (size_t i = 0; i < pieces.size(); ++i)
    {
        HudPiece& piece = pieces[i];
        piece.id = id++;
        piece.from = piece.rect;
        piece.image = sheet.copy(piece.rect).convertToFormat(QImage::Format_RGB32);
        // a drawn part's box keeps nothing of the named ones it reaches into
        if (i >= named)
        {
            QPainter painter(&piece.image);
            for (size_t n = 0; n < named; ++n)
                if (pieces[n].rect.intersects(piece.rect)) painter.fillRect(pieces[n].rect.intersected(piece.rect).translated(-piece.rect.topLeft()), Qt::black);
        }
    }
    return pieces;
}

QImage ComposeSheet(const QImage& opened, QSize size, const std::vector<HudPiece>& pieces)
{
    QImage sheet(size, QImage::Format_RGB32);
    sheet.fill(Qt::black);
    QPainter painter(&sheet);
    if (!opened.isNull()) painter.drawImage(0, 0, opened);
    for (const HudPiece& piece : pieces)
        if (!piece.from.isEmpty()) painter.fillRect(piece.from, Qt::black);
    // additive, so the brighter wins where boxes meet
    painter.setCompositionMode(QPainter::CompositionMode_Lighten);
    for (const HudPiece& piece : pieces)
        if (!piece.removed && !piece.image.isNull()) painter.drawImage(piece.rect.topLeft(), piece.image);
    return sheet;
}

bool PackPieces(std::vector<HudPiece>& pieces, QSize& size, QSize minimum, int largest)
{
    std::vector<QRect> fixed;
    std::vector<size_t> order;
    for (size_t i = 0; i < pieces.size(); ++i)
    {
        if (pieces[i].removed) continue;
        if (pieces[i].locked)
            fixed.push_back(pieces[i].rect);
        else
            order.push_back(i);
    }
    // tallest first, then widest, ties as they are now
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        const QRect& ra = pieces[a].rect;
        const QRect& rb = pieces[b].rect;
        if (ra.height() != rb.height()) return ra.height() > rb.height();
        if (ra.width() != rb.width()) return ra.width() > rb.width();
        return ra.y() != rb.y() ? ra.y() < rb.y() : ra.x() < rb.x();
    });
    QSize trying = minimum;
    auto holds = [&](QSize s) {
        for (const QRect& rect : fixed)
            if (!QRect(QPoint(0, 0), s).contains(rect)) return false;
        return true;
    };
    while (!holds(trying))
    {
        const QSize grown = GrownSheet(trying, largest);
        if (grown.isEmpty()) return false;
        trying = grown;
    }
    for (;;)
    {
        std::vector<QRect> taken = fixed;
        std::vector<QPoint> places;
        for (size_t i : order)
        {
            const QPoint at = FindRoom(trying, taken, pieces[i].rect.size(), false);
            if (at.x() < 0) break;
            places.push_back(at);
            taken.push_back(QRect(at, pieces[i].rect.size()));
        }
        if (places.size() == order.size())
        {
            for (size_t k = 0; k < order.size(); ++k) pieces[order[k]].rect.moveTopLeft(places[k]);
            size = trying;
            return true;
        }
        trying = GrownSheet(trying, largest);
        if (trying.isEmpty()) return false;
    }
}

QString MoveHudLines(const QString& text, const QString& spriteName, const QString& newName, const std::vector<HudMove>& moves, bool& changed)
{
    static const QRegularExpression space(QStringLiteral("\\s+"));
    changed = false;
    QStringList out;
    for (QString line : text.split(QLatin1Char('\n')))
    {
        const bool cr = line.endsWith(QLatin1Char('\r'));
        if (cr) line.chop(1);
        const int comment = line.indexOf(QStringLiteral("//"));
        const QString note = comment < 0 ? QString() : line.mid(comment);
        QStringList words = (comment < 0 ? line : line.left(comment)).split(space, Qt::SkipEmptyParts);
        bool ok[4] = {};
        if (words.size() >= 7)
            for (int i = 0; i < 4; ++i) words[3 + i].toInt(&ok[i]);
        if (words.size() >= 7 && ok[0] && ok[1] && ok[2] && ok[3] &&
            QDir::fromNativeSeparators(words[2]).compare(spriteName, Qt::CaseInsensitive) == 0)
        {
            const QRect rect(words[3].toInt(), words[4].toInt(), words[5].toInt(), words[6].toInt());
            QPoint by;
            bool found = false;
            for (const HudMove& move : moves)
                if (move.from.contains(rect)) by = move.by, found = true;
            for (const HudMove& move : moves)
                if (!found && move.from.intersects(rect)) by = move.by, found = true;
            if (!by.isNull() || words[2] != newName)
            {
                QString moved = QStringLiteral("%1\t\t%2 %3\t%4\t%5\t%6\t%7")
                                    .arg(words[0], words[1], newName)
                                    .arg(rect.x() + by.x())
                                    .arg(rect.y() + by.y())
                                    .arg(rect.width())
                                    .arg(rect.height());
                for (int i = 7; i < words.size(); ++i) moved += QLatin1Char(' ') + words[i];
                if (!note.isEmpty()) moved += QLatin1Char(' ') + note;
                line = moved;
                changed = true;
            }
        }
        out << (cr ? line + QLatin1Char('\r') : line);
    }
    return out.join(QLatin1Char('\n'));
}

QString DeathLines(const QString& name, const QString& spriteName, const QRect& rect)
{
    QString lines;
    for (const char* resolution : { "320", "640" })
        lines += QStringLiteral("d_%1\t\t%2 %3\t%4\t%5\t%6\t%7\n")
                     .arg(name, QString::fromLatin1(resolution), spriteName)
                     .arg(rect.x())
                     .arg(rect.y())
                     .arg(rect.width())
                     .arg(rect.height());
    return lines;
}

QString WithHudLines(const QString& hudText, const QString& lines)
{
    static const QRegularExpression space(QStringLiteral("\\s+"));
    auto key = [](const QString& line) {
        const QStringList words = line.trimmed().split(space, Qt::SkipEmptyParts);
        return words.size() >= 2 ? words[0].toLower() + QLatin1Char(' ') + words[1] : QString();
    };
    QStringList added = lines.split(QLatin1Char('\n'), Qt::SkipEmptyParts), out;
    QStringList replaced;
    for (const QString& line : added) replaced << key(line);
    bool first = true;
    int oldCount = 0, kept = 0;
    for (QString line : hudText.split(QLatin1Char('\n')))
    {
        if (line.endsWith(QLatin1Char('\r'))) line.chop(1);
        // the count is put back at the end
        if (first && !line.trimmed().isEmpty() && line.trimmed().split(space, Qt::SkipEmptyParts).size() == 1)
        {
            oldCount = line.trimmed().toInt();
            first = false;
            continue;
        }
        if (!line.trimmed().isEmpty()) first = false;
        if (!key(line).isEmpty() && replaced.contains(key(line)))
        {
            kept++;
            continue;
        }
        out << line;
    }
    while (!out.isEmpty() && out.last().trimmed().isEmpty()) out.removeLast();
    out << added;
    int entries = 0;
    for (const QString& line : out)
        if (line.section(QStringLiteral("//"), 0, 0).trimmed().split(space, Qt::SkipEmptyParts).size() >= 7) entries++;
    // the game reads as many as the count says, and some say more than they have: the count only grows by the new names
    const int count = std::max(entries, oldCount + static_cast<int>(added.size()) - kept);
    return QString::number(count) + QLatin1Char('\n') + out.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

}  // namespace hudicon
