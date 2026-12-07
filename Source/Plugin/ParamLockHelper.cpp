#include "ParamLockHelper.h"
#include "../suite/MidiCcControls.h"

namespace openglitch::ui {

ParamLockOverlayHelper::ParamLockOverlayHelper(OpenGlitchFXProcessor& processor, juce::Component& host)
    : processor_(processor), host_(host) {}

ParamLockOverlayHelper::~ParamLockOverlayHelper() {
    for (const auto& entry : entries_) {
        if (entry.component != nullptr) {
            entry.component->removeMouseListener(this);
        }
    }
}

void ParamLockOverlayHelper::registerControl(juce::Component& control, const juce::String& paramId, bool isComboBox) {
    registerDynamicControl(control, [paramId] { return paramId; }, isComboBox);
}

void ParamLockOverlayHelper::registerDynamicControl(juce::Component& control,
                                                    std::function<juce::String()> getParamId,
                                                    bool isComboBox) {
    control.addMouseListener(this, true);
    const auto clearMidi = [this, getParamId](const auto& previous) {
        processor_.midiCc.clearOverride(getParamId());
        if (previous) previous();
    };
    if (auto* button = dynamic_cast<juce::Button*>(&control))
        button->onClick = [clearMidi, previous = std::move(button->onClick)] { clearMidi(previous); };
    else if (auto* combo = dynamic_cast<juce::ComboBox*>(&control))
        combo->onChange = [clearMidi, previous = std::move(combo->onChange)] { clearMidi(previous); };
    entries_.push_back({ &control, std::move(getParamId), isComboBox });
}

const ParamLockOverlayHelper::Entry* ParamLockOverlayHelper::findEntryFor(const juce::Component* source) const {
    for (const auto* comp = source; comp != nullptr && comp != &host_; comp = comp->getParentComponent()) {
        for (const auto& entry : entries_) {
            if (entry.component == comp) {
                return &entry;
            }
        }
    }
    return nullptr;
}

void ParamLockOverlayHelper::mouseDown(const juce::MouseEvent& event) {
    if (!(event.mods.isPopupMenu() || event.mods.isAltDown())) {
        return;
    }
    const auto* entry = findEntryFor(event.eventComponent);
    if (entry == nullptr) {
        return;
    }
    const auto paramId = entry->getParamId();
    if (paramId.isEmpty()) {
        return;
    }

    const bool locked = processor_.isParamLocked(paramId);

    juce::PopupMenu menu;
    menu.setLookAndFeel(&host_.getLookAndFeel());
    menu.addItem(1, "Lock Param", true, locked);

    juce::PopupMenu cc;
    processor_.midiCc.addMenuItems(cc, paramId);
    menu.addSubMenu("MIDI CC", cc);
    juce::PopupMenu valueMenu;
    std::vector<float> valueItems;
    processor_.midiCc.addValueMenuItems(valueMenu, paramId, valueItems);
    menu.addSubMenu("Value", valueMenu);

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(entry->component).withDeletionCheck(host_),
                       [this, paramId, values = std::move(valueItems),
                        safeHost = juce::Component::SafePointer<juce::Component>(&host_)](int result) {
        if (safeHost == nullptr || processor_.midiCc.applyMenuItem(paramId, result)
            || processor_.midiCc.applyValueMenuItem(paramId, result, values))
            return;
        if (result == 1) {
            processor_.setParamLocked(paramId, !processor_.isParamLocked(paramId));
        }
    });
}

void ParamLockOverlayHelper::refreshMidiCc() const {
    for (const auto& entry : entries_) {
        if (entry.component->isVisible())
            refreshMidiCcControl(*entry.component, entry.getParamId(), processor_.parameters, processor_.midiCc);
    }
}

} // namespace openglitch::ui
