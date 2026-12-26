#pragma once

#include "PresetLibrary.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace openglitch::suite {

class SuiteButton final : public juce::TextButton {
public:
    using juce::TextButton::TextButton;
    void mouseDown(const juce::MouseEvent& event) override {
        if (!(event.mods.isPopupMenu() || event.mods.isAltDown())) juce::TextButton::mouseDown(event);
    }
    void mouseDrag(const juce::MouseEvent& event) override {
        if (!(event.mods.isPopupMenu() || event.mods.isAltDown())) juce::TextButton::mouseDrag(event);
    }
    void mouseUp(const juce::MouseEvent& event) override {
        if (!(event.mods.isPopupMenu() || event.mods.isAltDown())) juce::TextButton::mouseUp(event);
    }
    void mouseDoubleClick(const juce::MouseEvent& event) override {
        if (!(event.mods.isPopupMenu() || event.mods.isAltDown())) juce::TextButton::mouseDoubleClick(event);
    }
};

// Compact undo, A/B, and preset controls. The host plugin supplies the actions.
class SuiteBar final : public juce::Component,
                       private juce::Timer {
public:
    struct Hooks {
        std::function<void()> undo;
        std::function<void()> redo;
        std::function<bool()> canUndo;
        std::function<bool()> canRedo;
        std::function<bool()> abIsA;
        std::function<void()> selectA;
        std::function<void()> selectB;
        std::function<void()> copyAtoB;
        std::function<void()> copyBtoA;
        std::function<void(int index)> loadFactory;
        std::function<void(const juce::String& name)> loadUser;
        std::function<bool(const juce::String& name, juce::String& error)> saveUser;
        std::function<bool(const juce::String& from, const juce::String& to, juce::String& error)> renameUser;
        std::function<bool(const juce::String& name, juce::String& error)> deleteUser;
        std::function<juce::String()> currentLabel;
        std::function<bool()> currentIsFactory;
        std::function<bool()> currentIsEdited;
        std::function<int()> currentFactoryIndex;
    };

    SuiteBar(PresetLibrary& library, Hooks hooks);
    ~SuiteBar() override;

    void refresh();
    void resized() override;

private:
    enum class PromptMode { None, Save, Rename };

    void timerCallback() override;
    void openNamePrompt(PromptMode mode, const juce::String& initialText, const juce::String& renameFrom = {});
    void closeNamePrompt();
    void commitNamePrompt();
    void clearConfirmState();
    void rebuildList();
    void chooseListed(int comboId);
    void showError(const juce::String& error);
    const PresetLibrary::Entry* selectedEntry() const;

    PresetLibrary& library_;
    Hooks hooks_;
    std::vector<PresetLibrary::Entry> shown_;
    bool rebuilding_ = false;
    PromptMode promptMode_ = PromptMode::None;
    juce::String pendingRenameFrom_;
    bool confirmingReplace_ = false;
    juce::String pendingReplaceName_;
    bool confirmingDelete_ = false;
    juce::String pendingDeleteName_;

    SuiteButton undoButton_{ "UNDO" };
    SuiteButton redoButton_{ "REDO" };
    SuiteButton aButton_{ "A" };
    SuiteButton bButton_{ "B" };
    SuiteButton copyAtoBButton_{ "A>B" };
    SuiteButton copyBtoAButton_{ "B>A" };
    juce::TextEditor search_;
    SuiteButton previousButton_{ "<" };
    SuiteButton nextButton_{ ">" };
    juce::ComboBox presetBox_;
    juce::TextEditor nameEditor_;
    SuiteButton saveButton_{ "SAVE" };
    SuiteButton favoriteButton_{ "FAV" };
    SuiteButton renameButton_{ "REN" };
    SuiteButton deleteButton_{ "DEL" };
};

} // namespace openglitch::suite
