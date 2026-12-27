// Copyright (C) 2026 iQuit (https://github.com/iQuitt) 
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#pragma once

#include <QImage>
#include <QRect>
#include <QString>
#include <QStringList>

#include <string>
#include <vector>

// 640hud weapon list and kill icons drawn in the game's look; the sprite is additive, so black is clear.

struct HudIconLook
{
    QString label = QStringLiteral("PRIMARY");
    int brightness = 0;    // added to the weapon's greys
    float contrast = 1.0f; // about the middle grey
    bool alignRight = true;
    bool nameOverWeapon = false;  // as in CSO
};

namespace hudicon
{
constexpr int kCellWidth = 170;
constexpr int kCellHeight = 45;
constexpr int kSheetSize = 256;

// the weapon with alpha, from renders over black and over white
QImage Separate(const QImage& overBlack, const QImage& overWhite);

// turned to lie level
QImage Level(const QImage& weapon);

// whether the muzzle is on the left
bool MuzzleLeft(const QImage& weapon);

// one cell of the sprite
QImage MakeCell(const QImage& weapon, const HudIconLook& look, bool selected);

// cells down the left of a sheet
QImage MakeSheet(const std::vector<QImage>& cells);

// the sheet as an additive GoldSrc sprite
bool WriteSprite(const QImage& sheet, const std::string& path);

// which cells of a sheet are used
std::vector<bool> UsedCells(const QImage& sheet);

// the weapon's hud .txt lines: the list cell at "at", the selected one under it
QString HudText(const QString& spriteName, QPoint at = QPoint(0, 0));

// a kill icon, as the game's d_ icons: a grey weapon filling the box, muzzle on the right
QImage MakeDeathIcon(const QImage& weapon, const HudIconLook& look, QSize size);

// what is drawn in a picture, over black and cut to it; black or clear is empty
QImage PictureContent(const QImage& picture);

// a kill icon from a drawn picture: grey, made as big as the box lets it
QImage PictureDeathIcon(const QImage& picture, const HudIconLook& look, QSize size);

// the game's kill icon box for a weapon this size: 48 x 16 for a long one, 32 x 16 for a short one
QSize DeathIconSize(QSize weapon);

// the box a picture fills: 16 tall, as wide as its shape asks (16 to the sheet's width)
QSize PictureIconSize(QSize content);

// a rectangle of a sprite named in a hud .txt
struct HudEntry
{
    QString file;    // the .txt it is in, without .txt
    QString name;    // weapon, weapon_s, d_ak47...
    QString sprite;  // as the .txt names it: relative to sprites/, without .spr
    QRect rect;
    QString path;    // the .txt
};

// the 640 lines of a hud .txt
std::vector<HudEntry> ReadHudText(const QString& path);

// the folder a sheet's .txt files are in (its sprites/ folder, else its own) and the name they give it
void SheetPlace(const QString& sheetPath, QString& folder, QString& spriteName);

// the entries of the .txt files of these folders on this sprite
std::vector<HudEntry> SheetEntries(const QStringList& folders, const QString& spriteName);

// the first place for a box of this size clear of the taken rectangles and of anything drawn; on the left first when asked;
// (-1, -1) when there is none
QPoint FindRoom(const QImage& sheet, const std::vector<QRect>& taken, QSize size, bool leftFirst);
// the same in an empty sheet of this size
QPoint FindRoom(QSize sheet, const std::vector<QRect>& taken, QSize size, bool leftFirst);

// the next size of a full sheet: twice as tall, then twice as wide, up to largest; empty when it is that already
QSize GrownSheet(QSize size, int largest);

// a part of a sheet that moves as one
struct HudPiece
{
    int id = 0;
    QRect rect;                     // where it is
    QRect from;                     // where it was in the sheet opened; empty for a new one
    QImage image;                   // its pixels
    std::vector<HudEntry> entries;  // the .txt lines naming it
    bool locked = false;            // stays where it is
    bool removed = false;           // its place cleared
    int added = -1;                 // the weapon made for it, -1 for a part of the sheet opened
    bool kill = false;              // that weapon's kill icon, else its cells
    QString label;                  // what it is, for a new one
};

// the parts of a sheet: the rectangles its .txt files name, those of one weapon side by side and overlapping ones as one;
// what is drawn that nothing names, locked
std::vector<HudPiece> SheetPieces(const QImage& sheet, const std::vector<HudEntry>& entries);

// the sheet opened with the old places of its parts cleared, the parts drawn where they are
QImage ComposeSheet(const QImage& opened, QSize size, const std::vector<HudPiece>& pieces);

// the unlocked parts packed tightly, largest first, in the smallest sheet from minimum up to largest; false when they do not fit,
// nothing moved then
bool PackPieces(std::vector<HudPiece>& pieces, QSize& size, QSize minimum, int largest);

// a part moved from its place in the sheet opened
struct HudMove
{
    QRect from;
    QPoint by;
};

// a .txt with its lines on the sheet given the new name and the moved ones moved; changed tells whether any line was
QString MoveHudLines(const QString& text, const QString& spriteName, const QString& newName, const std::vector<HudMove>& moves, bool& changed);

// the hud.txt lines of a kill icon
QString DeathLines(const QString& name, const QString& spriteName, const QRect& rect);

// hud.txt with these lines in it: the ones of the same names replaced, the count on the first line set
QString WithHudLines(const QString& hudText, const QString& lines);
}
