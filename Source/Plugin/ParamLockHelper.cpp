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

namespace {
void showValueEntryDialog(OpenGlitchFXProcessor& processor,
                          juce::Component& target,
                          juce::LookAndFeel& lookAndFeel,
                          const juce::String& paramId) {
    auto* param = processor.parameters.getParameter(paramId);
    if (param == nullptr) return;
    auto* dialog = new juce::AlertWindow("Enter Value", param->getName(128), juce::MessageBoxIconType::NoIcon, &target);
    dialog->setLookAndFeel(&lookAndFeel);
    dialog->addTextEditor("value", param->getCurrentValueAsText(), param->getLabel());
    dialog->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<juce::Component> safeTarget(&target);
    juce::Component::SafePointer<juce::AlertWindow> safeDialog(dialog);
    dialog->enterModalState(true, juce::ModalCallbackFunction::create(
        [proc = &processor, safeTarget, safeDialog, paramId](int modalResult) {
            if (safeDialog != nullptr) safeDialog->setLookAndFeel(nullptr);
            if (modalResult != 1 || safeTarget == nullptr || safeDialog == nullptr) return;
            auto* p = proc->parameters.getParameter(paramId);
            auto* editor = safeDialog->getTextEditor("value");
            if (p == nullptr || editor == nullptr) return;
            const auto typed = editor->getText().trim();
            if (typed.isEmpty()) return;
            proc->midiCc.clearOverride(paramId);
            p->beginChangeGesture();
            p->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, p->getValueForText(typed)));
            p->endChangeGesture();
            safeTarget->repaint();
        }), true);
}
} // namespace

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
    if (dynamic_cast<const juce::TextEditor*>(event.originalComponent) != nullptr) {
        return;
    }
    const auto* entry = findEntryFor(event.eventComponent);
    if (entry == nullptr || entry->component == nullptr) {
        return;
    }
    const auto paramId = entry->getParamId();
    if (paramId.isEmpty()) {
        return;
    }

    const bool locked = processor_.isParamLocked(paramId);
    const bool isSlider = dynamic_cast<const juce::Slider*>(entry->component) != nullptr;

    juce::PopupMenu menu;
    menu.setLookAndFeel(&host_.getLookAndFeel());
    menu.addItem(1, "Lock Param", true, locked);
    menu.addItem(2, "Reset to Default");
    if (isSlider) {
        menu.addItem(3, "Enter Value...");
    }
    menu.addSeparator();

    juce::PopupMenu cc;
    processor_.midiCc.addMenuItems(cc, paramId);
    menu.addSubMenu("MIDI CC", cc);
    juce::PopupMenu valueMenu;
    std::vector<float> valueItems;
    processor_.midiCc.addValueMenuItems(valueMenu, paramId, valueItems);
    menu.addSubMenu("Value", valueMenu);

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(entry->component).withDeletionCheck(host_),
                       [proc = &processor_, paramId, values = std::move(valueItems),
                        safeControl = juce::Component::SafePointer<juce::Component>(entry->component),
                        safeHost = juce::Component::SafePointer<juce::Component>(&host_)](int result) {
        if (safeHost == nullptr || safeControl == nullptr || result == 0)
            return;
        if (proc->midiCc.applyMenuItem(paramId, result)
            || proc->midiCc.applyValueMenuItem(paramId, result, values))
            return;
        if (result == 1) {
            proc->setParamLocked(paramId, !proc->isParamLocked(paramId));
            return;
        }
        if (result == 2) {
            if (auto* param = proc->parameters.getParameter(paramId)) {
                proc->midiCc.clearOverride(paramId);
                param->beginChangeGesture();
                param->setValueNotifyingHost(param->getDefaultValue());
                param->endChangeGesture();
            }
            return;
        }
        if (result == 3) {
            if (auto* slider = dynamic_cast<juce::Slider*>(safeControl.getComponent());
                slider != nullptr && slider->getTextBoxPosition() != juce::Slider::NoTextBox && slider->isTextBoxEditable()) {
                slider->showTextBox();
                return;
            }
            showValueEntryDialog(*proc, *safeControl, safeHost->getLookAndFeel(), paramId);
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
