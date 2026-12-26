#pragma once

#include "EnvelopeEditorComponent.h"
#include "GlitchLookAndFeel.h"
#include "ParamLockHelper.h"
#include "../suite/MidiCcControls.h"
#include "PluginProcessor.h"
#include <array>
#include <juce_gui_basics/juce_gui_basics.h>

namespace openglitch::ui {

// Controls below the FX cards
class DetailPanelComponent final : public juce::Component {
public:
    DetailPanelComponent(OpenGlitchFXProcessor& processor, const GlitchLookAndFeel& lnf);

    void setTelemetry(const openglitch::core::MeterTelemetry& telemetry);
    void refreshFromState();
    // Dims controls that have no effect and names what turns them on.
    void refreshDependencies();

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboBoxAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    struct Card {
        juce::String title;
        juce::String subtitle;
        juce::Rectangle<float> bounds;
    };

    void setupCombo(juce::ComboBox& box, const char* paramId, const juce::String& caption, const juce::String& tooltip);
    void setupToggle(juce::ToggleButton& button, const char* paramId, const juce::String& tooltip);
    void setupBar(juce::Slider& slider, const char* paramId, const juce::String& caption, const juce::String& tooltip);
    void selectEnvelope(int index);
    bool isSelectedEnvelopeActive() const;

    OpenGlitchFXProcessor& processor_;
    const GlitchLookAndFeel& lnf_;

    std::array<Card, 4> cards_;
    std::vector<std::pair<juce::Component*, juce::String>> captions_;

    ParameterContextControl<juce::ComboBox> stutterSyncBox_;
    ParameterContextControl<juce::ComboBox> stutterReverseBox_;
    ParameterContextControl<juce::ToggleButton> stutterAdvanceButton_{ "ADVANCE" };
    ParameterContextControl<juce::Slider> stutterGateSlider_;
    ParameterContextControl<juce::Slider> stutterPitchSlider_;

    ParameterContextControl<juce::ComboBox> tapeDirectionBox_;
    ParameterContextControl<juce::ComboBox> tapeCurveBox_;
    ParameterContextControl<juce::ComboBox> tapeLengthBox_;
    ParameterContextControl<juce::ToggleButton> tapeSlipButton_{ "SLIP" };
    ParameterContextControl<juce::ToggleButton> tapeLowpassButton_{ "LPF" };
    ParameterContextControl<juce::ToggleButton> tapeFadeButton_{ "FADE" };

    std::array<ParameterContextControl<juce::TextButton>, 4> envTabs_;
    EnvelopeEditorComponent envEditor_;
    ParameterContextControl<juce::ToggleButton> envOnButton_{ "ON" };
    ParameterContextControl<juce::ComboBox> envRateBox_;
    ParameterContextControl<juce::Slider> envDepthSlider_;
    ParameterContextControl<juce::TextButton> envResetButton_{ "RESET" };
    std::unique_ptr<ButtonAttachment> envOnAttach_;
    std::unique_ptr<ComboBoxAttachment> envRateAttach_;
    std::unique_ptr<SliderAttachment> envDepthAttach_;
    int selectedEnv_ = 0;

    ParameterContextControl<juce::ComboBox> filterModeBox_;
    ParameterContextControl<juce::Slider> filterCutoffSlider_;
    ParameterContextControl<juce::Slider> filterResoSlider_;
    ParameterContextControl<juce::ComboBox> triggerModeBox_;
    ParameterContextControl<juce::ComboBox> triggerStartBox_;
    ParameterContextControl<juce::ComboBox> mixModeBox_;

    // Declared after the controls, so they are destroyed first
    std::vector<std::unique_ptr<ComboBoxAttachment>> comboAttachments_;
    std::vector<std::unique_ptr<ButtonAttachment>> buttonAttachments_;
    std::vector<std::unique_ptr<SliderAttachment>> sliderAttachments_;
    ParamLockOverlayHelper lockHelper_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DetailPanelComponent)
};

} // namespace openglitch::ui
