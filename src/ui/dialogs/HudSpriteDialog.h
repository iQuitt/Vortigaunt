// Copyright (C) 2026 iQuit (https://github.com/iQuitt) 
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#pragma once

#include "ui/HudIcon.h"

#include <QDialog>

#include <assimp/matrix4x4.h>

#include <map>
#include <memory>
#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTimer;
class HudSheetBoard;
class StudioModel;
class StudioModelView;

// Makes a weapon's 640hud sprite and hud .txt from its model.
class HudSpriteDialog : public QDialog
{
    Q_OBJECT
public:
    explicit HudSpriteDialog(QWidget* parent = nullptr);
    ~HudSpriteDialog() override;
    // every weapon of a folder onto the sheet; how many went on
    int addFolder(const QString& path);

private:
    void openModel(const QString& path);
    // a drawn kill icon, used instead of the model's
    void openPicture(const QString& path);
    // the names given from a file: weapon_<stem>, d_<stem>, its sprite
    void nameFrom(const QString& path);
    // the kill icon box: the game's own icon of the name, else by the weapon's length or the picture's shape
    void pickKillSize(QSize weapon, bool picture = false);
    // the size chosen; one not in the list is put in as a third
    void setKillSize(QSize box);
    // what the mode shows; a sheet of its own made again when nothing is on it
    void applyMode();
    // the fields the mode uses shown
    void showMode();
    bool killOnly() const;
    QSize emptySheet() const;
    QImage killIcon(QSize box) const;
    // the game's hud.txt line of a name, read again when the path changes
    const hudicon::HudEntry* gameEntry(const QString& name);
    void scheduleRender();
    void render();
    QImage drawWeapon(float yaw, float pitch);
    // turn, tilt and roll as one matrix
    aiMatrix4x4 turning() const;
    // a ring dragged in the view
    void turnByHandle(int axis, float degrees);
    void openSheet(const QString& path);
    void showSheetCells();
    void updateDrawn();
    bool save();

    // a weapon put on the sheet, with what it was made with, to be made again
    struct HudAddedWeapon
    {
        QString model, weapon, kill;  // kill empty when it has none
        QString picture;              // the kill icon drawn, else made from the model
        bool cells = true;            // list cells made, else only the kill icon
        int view = 0;
        double turn = 0, tilt = 0, roll = 0, contrast = 1;
        bool mirror = false, level = true, right = true, over = false, hands = false;
        QString label;
        int brightness = 0;
        QSize killSize;
        int overId = 0;      // the sheet's part whose place its cells took
        int killOverId = 0;  // the sheet's kill icon of the same name, whose place it took
        bool removed = false;
    };
    struct HudBoardState
    {
        std::vector<hudicon::HudPiece> pieces;
        QSize size;
        std::vector<HudAddedWeapon> added;
        int live = -1;
        bool liveKept = false, liveRemoved = false;
    };
    // the sheet opened, or an empty one, with nothing added
    void resetBoard();
    // the open model's weapon on the board, made again from the settings
    void updateLive();
    // the open weapon kept on the board; the same names made before give way
    void commitLive();
    HudAddedWeapon currentWeapon() const;
    void editWeapon(int added);
    void removePiece(int id);
    void pack();
    void pushUndo();
    void undo();
    void showBoardInfo();
    QString spriteName() const;
    HudIconLook look() const;
    QString outputFolder() const;

    QLineEdit* m_modelEdit = nullptr;
    QLineEdit* m_pictureEdit = nullptr;
    QComboBox* m_makeCombo = nullptr;
    QFormLayout* m_lookForm = nullptr;
    QFormLayout* m_outputForm = nullptr;
    QWidget* m_cellsPreview = nullptr;
    QLabel* m_deathNote = nullptr;
    QComboBox* m_viewCombo = nullptr;
    QDoubleSpinBox* m_turnSpin = nullptr;
    QDoubleSpinBox* m_tiltSpin = nullptr;
    QDoubleSpinBox* m_rollSpin = nullptr;
    QCheckBox* m_mirrorCheck = nullptr;
    QCheckBox* m_levelCheck = nullptr;
    QComboBox* m_labelCombo = nullptr;
    QSpinBox* m_brightnessSpin = nullptr;
    QDoubleSpinBox* m_contrastSpin = nullptr;
    QCheckBox* m_rightCheck = nullptr;
    QCheckBox* m_overCheck = nullptr;
    QCheckBox* m_handsCheck = nullptr;
    QLineEdit* m_sheetEdit = nullptr;
    QComboBox* m_cellsCombo = nullptr;
    QComboBox* m_largestCombo = nullptr;
    QCheckBox* m_deathCheck = nullptr;
    QLineEdit* m_deathEdit = nullptr;
    QComboBox* m_deathSizeCombo = nullptr;
    QLineEdit* m_hudEdit = nullptr;
    QLabel* m_deathPreview = nullptr;
    HudSheetBoard* m_board = nullptr;
    QLabel* m_boardInfo = nullptr;
    QLineEdit* m_spriteEdit = nullptr;
    QLineEdit* m_weaponEdit = nullptr;
    QLineEdit* m_outputEdit = nullptr;
    QPushButton* m_saveButton = nullptr;
    QLabel* m_normalPreview = nullptr;
    QLabel* m_selectedPreview = nullptr;
    QLabel* m_status = nullptr;
    StudioModelView* m_view = nullptr;
    // off-screen render for the icon
    std::unique_ptr<StudioModelView> m_render;
    QTimer* m_renderTimer = nullptr;
    std::shared_ptr<StudioModel> m_model;
    std::shared_ptr<StudioModel> m_drawn;  // m_model, or a copy without the hands
    std::vector<std::vector<std::vector<bool>>> m_hands;
    QImage m_weapon;
    QImage m_picture;        // the kill icon drawn, null for the model's
    QString m_gameHudPath;   // the hud.txt m_gameEntries were read from
    std::vector<hudicon::HudEntry> m_gameEntries;
    QImage m_opened;         // the sheet opened, null for one of its own
    QString m_openedName;    // the name the .txt files give it
    std::vector<hudicon::HudEntry> m_entries;   // what the .txt files say is in it
    std::vector<HudAddedWeapon> m_added;
    int m_live = -1;            // the one the open model makes
    bool m_liveKept = false;    // kept, so the next model is a new one
    bool m_liveRemoved = false; // taken off; back with the next model or Add to sheet
    bool m_loading = false;
    QString m_lastStem;         // the names given from it are replaced by the next model's
    std::vector<HudBoardState> m_undo;
    int m_shownLook = -1;    // last view the camera was set to
};
