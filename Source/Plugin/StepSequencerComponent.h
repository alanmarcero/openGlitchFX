#pragma once

#include "GlitchLookAndFeel.h"
#include "Parameters.h"
#include "../Core/BeatStepSequencer.h"
#include "../suite/ParameterUndo.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

class MidiCcMapping;

namespace openglitch::ui {

class StepSequencerComponent final : public juce::Component, public juce::TooltipClient {
public:
    struct LockCallbacks {
        std::function<bool(const juce::String&)> isLocked;
        std::function<void(const juce::String&, bool)> setLocked;
        std::function<void()> unlockAll;
        std::function<bool()> hasAnyLocked;
    };

    StepSequencerComponent(juce::AudioProcessorValueTreeState& apvts,
                           const GlitchLookAndFeel& lnf,
                           openglitch::suite::ParameterUndo& undo,
                           MidiCcMapping* midiCc = nullptr);
    ~StepSequencerComponent() override;

    void setLockCallbacks(LockCallbacks callbacks) { lockCallbacks_ = std::move(callbacks); }

    void setPlayheadState(int currentStep, float barPhase, bool isStepActive, float gateEnvelope);
    void setMidiTriggerMode(bool midiMode);
    // Repaints after pad edits made elsewhere: preset load, undo, A/B or automation.
    void refreshPattern();
    bool isMidiTriggerMode() const { return midiMode_; }
    void applyPreset(openglitch::core::StepPatternPreset preset);
    void invertPattern();
    void resetAllStepFxMasksToAll();
    void randomizePattern(uint32_t seed, int intensity);

    // Paint target mode: -1 = All FX (default), 0..14 = specific Glitch FX index
    void setPaintTargetFx(int fxIndex);
    int getPaintTargetFx() const { return paintTargetFx_; }
    int countStepsRoutingToFx(int fxIndex) const;
    int loopLength() const;
    int stepsPerBeat() const;
    static juce::String spanDuration(int steps, int stepsPerBeat);

    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseExit(const juce::MouseEvent& event) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    juce::String getTooltip() override;

private:
    struct ContiguousRun {
        int startStep = 0;
        int endStep = 0;
        uint16_t fxMask = 0u;
        int length() const { return endStep - startStep + 1; }
    };

    int getStepAtPosition(juce::Point<float> pos) const;
    juce::Rectangle<float> getStepBounds(int stepIndex) const;

    void setStepParam(int stepIndex, bool state);
    bool getStepParam(int stepIndex) const;

    void setStepFxMaskParam(int stepIndex, uint16_t mask);
    void setUnlockedStepFxMaskBits(int stepIndex, uint16_t desiredMask);
    uint16_t getStepFxMaskParam(int stepIndex) const;
    uint16_t getEffectiveStepFxMask(int stepIndex) const;
    ContiguousRun findContiguousRun(int stepIndex) const;

    bool isParamLocked(const juce::String& paramId) const;
    bool isStepLocked(int stepIndex) const;
    void setStepLocked(int stepIndex, bool locked);

    void ensureFxAudible(int fxIndex);
    void applyPaintBrushToStep(int stepIndex, bool isInitialClick);
    void showStepContextMenu(int stepIndex);
    static juce::String formatStepFxBadge(uint16_t mask, int spanLen, int stepsPerBeat);

    juce::AudioProcessorValueTreeState& apvts_;
    const GlitchLookAndFeel& lnf_;
    openglitch::suite::ParameterUndo& undo_;
    MidiCcMapping* midiCc_;
    LockCallbacks lockCallbacks_;
    bool gestureOpen_ = false;

    int currentStep_ = 0;
    int hoveredStep_ = -1;
    float barPhase_ = 0.0f;
    bool isStepActive_ = false;
    float gateEnvelope_ = 0.0f;
    bool midiMode_ = false;

    int paintTargetFx_ = -1; // -1 = ALL FX, 0..14 = specific FX brush
    bool dragTargetState_ = true;
    std::array<int, 34> shownShape_{};
};

} // namespace openglitch::ui
