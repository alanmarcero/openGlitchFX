#include "PluginProcessor.h"
#include "FactoryPatterns.h"
#include "PluginEditor.h"
#include <cmath>

namespace {

const juce::Identifier kEnvelopesNode{ "ENVELOPES" };

juce::Identifier envelopePropertyId(openglitch::core::EnvTarget target) {
    return juce::Identifier("env" + juce::String(static_cast<int>(target)));
}

juce::String encodePoints(const std::vector<openglitch::core::EnvelopePoint>& points) {
    juce::StringArray pairs;
    for (const auto& p : points) {
        pairs.add(juce::String(p.x, 4) + "," + juce::String(p.y, 4));
    }
    return pairs.joinIntoString(";");
}

std::vector<openglitch::core::EnvelopePoint> decodePoints(const juce::String& text) {
    std::vector<openglitch::core::EnvelopePoint> points;
    for (const auto& pair : juce::StringArray::fromTokens(text, ";", {})) {
        const auto x = pair.upToFirstOccurrenceOf(",", false, false).getFloatValue();
        const auto y = pair.fromFirstOccurrenceOf(",", false, false).getFloatValue();
        points.push_back({ std::clamp(x, 0.0f, 1.0f), std::clamp(y, 0.0f, 1.0f) });
    }
    return points;
}

} // namespace

namespace {
std::vector<openglitch::suite::FactoryPresetInfo> factoryPresetInfos() {
    std::vector<openglitch::suite::FactoryPresetInfo> infos;
    infos.reserve(static_cast<size_t>(openglitch::patterns::count()));
    for (int i = 0; i < openglitch::patterns::count(); ++i) {
        infos.push_back({ openglitch::patterns::name(i), openglitch::patterns::group(i) });
    }
    return infos;
}
} // namespace

OpenGlitchFXProcessor::OpenGlitchFXProcessor()
    : AudioProcessor(BusesProperties()
                     .withInput("Input", juce::AudioChannelSet::stereo(), true)
                     .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, juce::Identifier("OpenGlitchFXParameters"), openglitch::params::createParameterLayout()),
      undo_(*this,
            [this] { return captureExtra(); },
            [this](const juce::ValueTree& extra) { applyExtra(extra); }),
      presets_("openGlitchFX", factoryPresetInfos()) {
    using openglitch::core::EnvTarget;
    for (int env = 0; env < static_cast<int>(EnvTarget::Count); ++env) {
        const auto target = static_cast<EnvTarget>(env);
        setEnvelopePoints(target, openglitch::core::ModEnvelope::defaultPoints(target));
    }
    for (int i = 0; i < 32; ++i) {
        stepParams_[static_cast<size_t>(i)] = parameters.getRawParameterValue(openglitch::params::stepParamId(i));
        stepFxParams_[static_cast<size_t>(i)] = parameters.getRawParameterValue(openglitch::params::stepFxParamId(i));
        stepExtraFxParams_[static_cast<size_t>(i)] = parameters.getRawParameterValue(openglitch::params::stepExtraFxParamId(i));
    }
    undo_.suspend();
    applyFactory(openglitch::patterns::defaultIndex());
    ab_.reset(slotState());
    undo_.resume();
    undo_.onEdit = [this] {
        if (!loadingPreset_) {
            presetEdited_ = true;
        }
    };
}

std::vector<openglitch::core::EnvelopePoint> OpenGlitchFXProcessor::getEnvelopePoints(openglitch::core::EnvTarget target) const {
    const auto node = parameters.state.getChildWithName(kEnvelopesNode);
    const auto points = decodePoints(node.getProperty(envelopePropertyId(target)).toString());
    return points.empty() ? openglitch::core::ModEnvelope::defaultPoints(target) : points;
}

void OpenGlitchFXProcessor::setEnvelopePoints(openglitch::core::EnvTarget target,
                                              const std::vector<openglitch::core::EnvelopePoint>& points) {
    auto node = parameters.state.getOrCreateChildWithName(kEnvelopesNode, nullptr);
    node.setProperty(envelopePropertyId(target), encodePoints(points), nullptr);
    core_.setEnvelopePoints(target, points);
    undo_.markDirty();
}

void OpenGlitchFXProcessor::syncEnvelopePointsToCore() {
    using openglitch::core::EnvTarget;
    for (int env = 0; env < static_cast<int>(EnvTarget::Count); ++env) {
        const auto target = static_cast<EnvTarget>(env);
        core_.setEnvelopePoints(target, getEnvelopePoints(target));
    }
}

void OpenGlitchFXProcessor::prepareToPlay(double sampleRate, int /*samplesPerBlock*/) {
    core_.prepare(sampleRate);
    processingSampleRate_ = std::max(1000.0, sampleRate);
    visualBeat_.store(0.0f, std::memory_order_relaxed);
    syncParametersToCore();
}

void OpenGlitchFXProcessor::releaseResources() {
    core_.reset();
}

bool OpenGlitchFXProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto& mainIn = layouts.getMainInputChannelSet();
    const auto& mainOut = layouts.getMainOutputChannelSet();

    if (mainIn != juce::AudioChannelSet::mono() && mainIn != juce::AudioChannelSet::stereo()) {
        return false;
    }

    return mainIn == mainOut;
}

void OpenGlitchFXProcessor::syncParametersToCore() {
    using namespace openglitch::params;
    using openglitch::core::GlitchFxId;

    // 1. 32-Step Beat Sequencer Pattern + Per-Pad 15-FX Routing Bitmask
    for (int i = 0; i < 32; ++i) {
        const auto idx = static_cast<size_t>(i);
        if (stepParams_[idx] != nullptr) {
            core_.setStep(i, midiCc.valueFor(stepParams_[idx]) > 0.5f);
        }
        uint16_t mask = 0u;
        if (stepFxParams_[idx] != nullptr) {
            mask |= static_cast<uint16_t>(std::lround(midiCc.valueFor(stepFxParams_[idx]))) & 0x3FFu;
        }
        if (stepExtraFxParams_[idx] != nullptr) {
            mask |= static_cast<uint16_t>((static_cast<uint32_t>(std::lround(midiCc.valueFor(stepExtraFxParams_[idx]))) & 0x1Fu) << 10u);
        }
        core_.setStepFxMask(i, mask);
    }

    // 2. Gate smoothing
    const float smoothMs = midiCc.valueFor(kSmoothMs);
    core_.setGateSmoothingMs(smoothMs);
    core_.setSequenceLength(static_cast<int>(std::round(midiCc.valueFor(kSequenceLength))));
    core_.setSequencerSwing(midiCc.valueFor(kSequencerSwing));
    constexpr float kRates[] = { 0.5f, 1.0f, 2.0f };
    const int rateIdx = std::clamp(static_cast<int>(std::round(midiCc.valueFor(kPatternRate))), 0, 2);
    core_.setPatternRate(kRates[rateIdx]);
    core_.setPatternChance(midiCc.valueFor(kPatternChance));
    core_.setKeepSubEnabled(midiCc.valueFor(kKeepSub) > 0.5f);

    // 3. All 15 Glitch FX
    auto syncFx = [&](GlitchFxId id, const char* amtId, const char* onId) {
        const float amt = midiCc.valueFor(amtId) * 0.01f;
        const bool on = midiCc.valueFor(onId) > 0.5f;
        core_.setEffectAmount(id, amt);
        core_.setEffectEnabled(id, on);
    };

    // Row 1 (Phase 1: 5 FX)
    syncFx(GlitchFxId::Bitcrush,    kBitcrushAmt,    kBitcrushOn);
    syncFx(GlitchFxId::Downsample,  kDownsampleAmt,  kDownsampleOn);
    syncFx(GlitchFxId::Stutter,     kStutterAmt,     kStutterOn);
    syncFx(GlitchFxId::TapeStop,    kTapeStopAmt,    kTapeStopOn);
    syncFx(GlitchFxId::RingMod,     kRingModAmt,     kRingModOn);

    // Row 2 (Phase 2: 5 Additional FX -> 10 Total)
    syncFx(GlitchFxId::Reverse,     kReverseAmt,     kReverseOn);
    syncFx(GlitchFxId::Chopper,     kChopperAmt,     kChopperOn);
    syncFx(GlitchFxId::PitchGlitch, kPitchGlitchAmt, kPitchGlitchOn);
    syncFx(GlitchFxId::CombReso,    kCombResoAmt,    kCombResoOn);
    syncFx(GlitchFxId::Wavefold,    kWavefoldAmt,    kWavefoldOn);

    syncFx(GlitchFxId::Chorus, kChorusAmt, kChorusOn);
    syncFx(GlitchFxId::Flanger, kFlangerAmt, kFlangerOn);
    syncFx(GlitchFxId::Phaser, kPhaserAmt, kPhaserOn);
    syncFx(GlitchFxId::PingPong, kPingPongAmt, kPingPongOn);
    syncFx(GlitchFxId::Saturation, kSaturationAmt, kSaturationOn);

    // 4. Buffer, tape, filter, envelopes, trigger
    using namespace openglitch::core;
    auto choice = [&](const char* id) { return static_cast<int>(std::round(midiCc.valueFor(id))); };
    auto flag = [&](const char* id) { return midiCc.valueFor(id) > 0.5f; };
    auto value = [&](const char* id) { return midiCc.valueFor(id); };

    StutterSettings stutter;
    stutter.syncedSliceBeats = kStutterSliceBeats[static_cast<size_t>(std::clamp(choice(kStutterSync), 0, 5))];
    stutter.advance = flag(kStutterAdvance);
    stutter.reverse = static_cast<StutterReverse>(choice(kStutterReverse));
    stutter.gate = value(kStutterGate) * 0.01f;
    stutter.pitchStepSemitones = value(kStutterPitch);
    core_.setStutterSettings(stutter);

    TapeStopSettings tape;
    tape.direction = static_cast<TapeDirection>(choice(kTapeDirection));
    tape.stepped = choice(kTapeCurve) == 1;
    tape.slip = flag(kTapeSlip);
    tape.lowpass = flag(kTapeLowpass);
    tape.fade = flag(kTapeFade);
    core_.setTapeStopSettings(tape, kNoteLengthBeats[static_cast<size_t>(std::clamp(choice(kTapeLength), 0, 6))]);

    core_.setFilter(static_cast<FilterMode>(choice(kFilterMode)), value(kFilterCutoff), value(kFilterReso) * 0.01f);

    for (size_t env = 0; env < kEnvDescriptors.size(); ++env) {
        const auto& desc = kEnvDescriptors[env];
        const auto lengthBeats = kNoteLengthBeats[static_cast<size_t>(std::clamp(choice(desc.rateParamId), 0, 6))];
        core_.setEnvelopeSettings(static_cast<EnvTarget>(env), { flag(desc.onParamId), value(desc.depthParamId) * 0.01f, lengthBeats });
    }

    core_.setTriggerMode(static_cast<TriggerMode>(choice(kTriggerMode)), choice(kTriggerStart) == 1);
    core_.setMixMode(static_cast<MixMode>(choice(kMixMode)));

    // 5. Master
    core_.setMasterMix(midiCc.valueFor(kMasterMix) * 0.01f);
    core_.setMasterGainDb(midiCc.valueFor(kMasterGain));
    core_.setMasterBypassed(midiCc.valueFor(kMasterPower) < 0.5f);
}

void OpenGlitchFXProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    juce::ScopedNoDenormals noDenormals;

    syncParametersToCore();

    const auto* playHead = getPlayHead();
    const auto position = playHead != nullptr ? playHead->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>{};
    const auto hostTempo = position ? position->getBpm() : juce::Optional<double>{};
    // Hold the displayed phase when the host stops, while allowing the internal sequencer to run.
    const bool hostPlaying = position && position->getIsPlaying();
    const auto hostPpq = hostPlaying ? position->getPpqPosition() : juce::Optional<double>{};
    bool useHostSync = false;
    double bpm = 120.0;
    double internalPpq = 0.0;
    const auto samplesToPpq = [this](int samples, double tempo) {
        return static_cast<double>(samples) * std::clamp(tempo, 20.0, 300.0) / (60.0 * processingSampleRate_);
    };
    const auto updateTransport = [&](int offset) {
        useHostSync = midiCc.valueFor(openglitch::params::kHostSync) > 0.5f;
        bpm = static_cast<double>(midiCc.valueFor(openglitch::params::kInternalBpm));
        if (useHostSync && hostTempo && *hostTempo > 10.0)
            bpm = *hostTempo;
        const auto ppq = hostPpq ? *hostPpq + samplesToPpq(offset, bpm) : internalPpq;
        core_.setTransport(bpm, useHostSync, hostPpq.hasValue(), ppq);
    };
    updateTransport(0);

    const int totalNumInputChannels = getTotalNumInputChannels();
    const int totalNumOutputChannels = getTotalNumOutputChannels();
    const int numSamples = buffer.getNumSamples();

    for (int ch = totalNumInputChannels; ch < totalNumOutputChannels; ++ch) {
        buffer.clear(ch, 0, numSamples);
    }

    if (numSamples == 0 || totalNumInputChannels == 0) {
        return;
    }

    float* leftChannel = buffer.getWritePointer(0);
    float* rightChannel = (totalNumInputChannels > 1) ? buffer.getWritePointer(1) : nullptr;

    int rendered = 0;
    bool clipped = false;
    const auto renderUntil = [&](int end) {
        if (end <= rendered) return;
        core_.processBlock(leftChannel + rendered, rightChannel != nullptr ? rightChannel + rendered : nullptr,
                           end - rendered, numSamples - rendered);
        clipped |= core_.getTelemetry().clipOut;
        internalPpq += samplesToPpq(end - rendered, bpm);
        rendered = end;
    };
    for (const auto metadata : midiMessages) {
        if (metadata.numBytes > 3) continue;
        const auto message = metadata.getMessage();
        if (message.isController() && midiCc.hasMapping(message.getControllerNumber())) {
            renderUntil(std::clamp(metadata.samplePosition, rendered, numSamples));
            if (midiCc.applyCc(message.getControllerNumber(), message.getControllerValue()))
                syncParametersToCore();
            updateTransport(rendered);
        } else if (message.isNoteOnOrOff()) {
            core_.queueMidiNote(metadata.samplePosition - rendered, message.getNoteNumber(), message.isNoteOn());
        }
    }
    renderUntil(numSamples);
    if (clipped)
        core_.holdClipForBlock();
    if (!useHostSync || !position || hostPlaying) {
        const double ppq = core_.getClockPpq();
        visualBeat_.store(static_cast<float>(ppq - std::floor(ppq)), std::memory_order_relaxed);
    }
}

double OpenGlitchFXProcessor::getTailLengthSeconds() const {
    const bool echoEnabled = midiCc.valueFor(openglitch::params::kPingPongOn) > 0.5f;
    const float amount = midiCc.valueFor(openglitch::params::kPingPongAmt);
    // The comb resonator rings for up to about 130 ms.
    const bool combRings = midiCc.valueFor(openglitch::params::kCombResoOn) > 0.5f
        && midiCc.valueFor(openglitch::params::kCombResoAmt) > 1.0e-4f;
    return std::max(echoEnabled && amount > 0.01f ? 40.0 : 0.0, combRings ? 0.15 : 0.0);
}

juce::AudioProcessorEditor* OpenGlitchFXProcessor::createEditor() {
    return new OpenGlitchFXEditor(*this);
}

int OpenGlitchFXProcessor::getNumPrograms() {
    return openglitch::patterns::count();
}

int OpenGlitchFXProcessor::getCurrentProgram() {
    return juce::jlimit(0, std::max(0, getNumPrograms() - 1), currentProgram_);
}

void OpenGlitchFXProcessor::setCurrentProgram(int index) {
    if (!juce::isPositiveAndBelow(index, getNumPrograms())) {
        return;
    }
    // A host often repeats the current program after restoring a session.
    // Applying it again would replace the saved sound with the factory pattern.
    if (programApplied_ && index == currentProgram_) {
        return;
    }
    loadFactoryProgram(index);
}

const juce::String OpenGlitchFXProcessor::getProgramName(int index) {
    return openglitch::patterns::name(index);
}

void OpenGlitchFXProcessor::changeProgramName(int, const juce::String&) {}

void OpenGlitchFXProcessor::applyFactory(int index) {
    const auto locked = snapshotLockedParameters();
    openglitch::patterns::apply(parameters, index);
    resetEnvelopes();
    restoreLockedParameters(locked);
    currentProgram_ = index;
    programApplied_ = true;
    presetIsFactory_ = true;
    presetLabel_ = openglitch::patterns::name(index);
    presetEdited_ = false;
    syncParametersToCore();
    ++stateVersion_;
}

void OpenGlitchFXProcessor::resetEnvelopes() {
    using openglitch::core::EnvTarget;
    for (int env = 0; env < static_cast<int>(EnvTarget::Count); ++env) {
        const auto target = static_cast<EnvTarget>(env);
        setEnvelopePoints(target, openglitch::core::ModEnvelope::defaultPoints(target));
    }
}

void OpenGlitchFXProcessor::loadFactoryProgram(int index) {
    if (!juce::isPositiveAndBelow(index, openglitch::patterns::count())) {
        return;
    }
    const juce::ScopedValueSetter<bool> loading(loadingPreset_, true);
    undo_.perform("Program", [this, index] { applyFactory(index); });
}

void OpenGlitchFXProcessor::loadUserPreset(const juce::String& name) {
    const auto tree = presets_.loadUser(name);
    if (!tree.isValid()) {
        return;
    }
    const juce::ScopedValueSetter<bool> loading(loadingPreset_, true);
    undo_.perform("Preset", [this, tree, name] {
        restoreMusicalState(tree);
        presetIsFactory_ = false;
        presetLabel_ = name.trim();
        presetEdited_ = false;
        programApplied_ = true;
    });
}

bool OpenGlitchFXProcessor::saveUserPreset(const juce::String& name, juce::String& error) {
    const auto saved = presets_.saveUser(name, musicalState(), error);
    if (saved) {
        presetIsFactory_ = false;
        presetLabel_ = name.trim();
        presetEdited_ = false;
    }
    return saved;
}

bool OpenGlitchFXProcessor::renameUserPreset(const juce::String& from, const juce::String& to, juce::String& error) {
    const auto renamed = presets_.renameUser(from, to, error);
    if (renamed && presetLabel_ == from.trim()) {
        presetLabel_ = to.trim();
    }
    return renamed;
}

bool OpenGlitchFXProcessor::deleteUserPreset(const juce::String& name, juce::String& error) {
    return presets_.deleteUser(name, error);
}

juce::ValueTree OpenGlitchFXProcessor::musicalState() {
    auto tree = parameters.copyState();
    tree.removeChild(tree.getChildWithName("SUITE_AB"), nullptr);
    tree.removeChild(tree.getChildWithName("LOCKED_PARAMS"), nullptr);
    for (const char* property : { "suiteProgram", "abActive", "presetLabel", "presetFactory", "presetEdited" }) {
        tree.removeProperty(property, nullptr);
    }
    return tree;
}

// The musical state plus the preset name, so each A/B slot keeps its own.
juce::ValueTree OpenGlitchFXProcessor::slotState() {
    auto tree = musicalState();
    tree.setProperty("suiteProgram", currentProgram_, nullptr);
    tree.setProperty("presetLabel", presetLabel_, nullptr);
    tree.setProperty("presetFactory", presetIsFactory_, nullptr);
    tree.setProperty("presetEdited", presetEdited_, nullptr);
    return tree;
}

void OpenGlitchFXProcessor::restoreSlot(const juce::ValueTree& slot) {
    restoreMusicalState(slot);
    currentProgram_ = static_cast<int>(slot.getProperty("suiteProgram", currentProgram_));
    presetLabel_ = slot.getProperty("presetLabel", presetLabel_).toString();
    presetIsFactory_ = static_cast<bool>(slot.getProperty("presetFactory", presetIsFactory_));
    presetEdited_ = static_cast<bool>(slot.getProperty("presetEdited", presetEdited_));
}

juce::ValueTree OpenGlitchFXProcessor::captureExtra() const {
    juce::ValueTree extra("SUITE_EXTRA");
    extra.appendChild(parameters.state.getChildWithName(kEnvelopesNode).createCopy(), nullptr);
    extra.setProperty("program", currentProgram_, nullptr);
    extra.setProperty("applied", programApplied_, nullptr);
    extra.setProperty("factory", presetIsFactory_, nullptr);
    extra.setProperty("label", presetLabel_, nullptr);
    extra.setProperty("edited", presetEdited_, nullptr);
    return extra;
}

void OpenGlitchFXProcessor::applyExtra(const juce::ValueTree& extra) {
    if (const auto envelopes = extra.getChildWithName(kEnvelopesNode); envelopes.isValid()) {
        auto existing = parameters.state.getChildWithName(kEnvelopesNode);
        if (existing.isValid()) {
            parameters.state.removeChild(existing, nullptr);
        }
        parameters.state.appendChild(envelopes.createCopy(), nullptr);
        syncEnvelopePointsToCore();
    }
    currentProgram_ = static_cast<int>(extra.getProperty("program", currentProgram_));
    programApplied_ = static_cast<bool>(extra.getProperty("applied", programApplied_));
    presetIsFactory_ = static_cast<bool>(extra.getProperty("factory", presetIsFactory_));
    presetLabel_ = extra.getProperty("label", presetLabel_).toString();
    presetEdited_ = static_cast<bool>(extra.getProperty("edited", presetEdited_));
    ++stateVersion_;
}

void OpenGlitchFXProcessor::restoreMusicalState(const juce::ValueTree& state) {
    if (!state.isValid()) {
        return;
    }
    const auto locked = snapshotLockedParameters();
    undo_.suspend();
    auto restored = state.createCopy();
    restored.removeChild(restored.getChildWithName("SUITE_AB"), nullptr);
    restored.removeChild(restored.getChildWithName("LOCKED_PARAMS"), nullptr);
    parameters.replaceState(restored);
    restoreLockedParameters(locked);
    syncParametersToCore();
    syncEnvelopePointsToCore();
    ++stateVersion_;
    undo_.resume();
}

void OpenGlitchFXProcessor::selectAbSlot(bool slotA) {
    if (slotA == ab_.isA()) {
        return;
    }
    restoreSlot(ab_.toggle(slotState()));
    undo_.useHistory(slotA ? 0 : 1);
}

void OpenGlitchFXProcessor::copyAbAtoB() {
    if (const auto loaded = ab_.copyAtoB(slotState()); loaded.isValid()) {
        restoreSlot(loaded);
    }
    undo_.clearHistory(1);
}

void OpenGlitchFXProcessor::copyAbBtoA() {
    if (const auto loaded = ab_.copyBtoA(slotState()); loaded.isValid()) {
        restoreSlot(loaded);
    }
    undo_.clearHistory(0);
}

void OpenGlitchFXProcessor::getStateInformation(juce::MemoryBlock& destData) {
    ab_.rememberActive(slotState());
    auto tree = slotState();
    tree.setProperty("abActive", ab_.isA() ? "A" : "B", nullptr);
    tree.setProperty("editorScale", editorScale_.load(), nullptr);
    juce::ValueTree slots("SUITE_AB");
    auto slotA = ab_.slotA().createCopy();
    slotA.setProperty("slot", "A", nullptr);
    auto slotB = ab_.slotB().createCopy();
    slotB.setProperty("slot", "B", nullptr);
    slots.appendChild(slotA, nullptr);
    slots.appendChild(slotB, nullptr);
    tree.appendChild(slots, nullptr);
    {
        const std::lock_guard<std::mutex> guard(lockMutex_);
        if (!lockedParams_.empty()) {
            juce::ValueTree locks("LOCKED_PARAMS");
            for (const auto& id : lockedParams_) {
                juce::ValueTree item("LOCK");
                item.setProperty("id", id, nullptr);
                locks.appendChild(item, nullptr);
            }
            tree.appendChild(locks, nullptr);
        }
    }
    midiCc.writeState(tree);
    if (auto xmlState = tree.createXml()) {
        copyXmlToBinary(*xmlState, destData);
    }
}

void OpenGlitchFXProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (auto xmlState = getXmlFromBinary(data, sizeInBytes)) {
        if (xmlState->hasTagName(parameters.state.getType())) {
            auto restored = juce::ValueTree::fromXml(*xmlState);
            midiCc.restoreState(restored);
            restored.removeChild(restored.getChildWithName("MidiCcMappings"), nullptr);
            // Missing v1.2 parameters must not retain values from the previously loaded session.
            for (auto* parameter : getParameters()) {
                auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter);
                if (ranged != nullptr && ranged->getVersionHint() == 2
                    && !restored.getChildWithProperty("id", ranged->paramID).isValid()) {
                    juce::ValueTree value("PARAM");
                    value.setProperty("id", ranged->paramID, nullptr);
                    const float fallback = ranged->paramID.startsWith("step_fx_extra_") ? 0.0f
                        : ranged->convertFrom0to1(ranged->getDefaultValue());
                    value.setProperty("value", fallback, nullptr);
                    restored.appendChild(value, nullptr);
                }
            }
            const auto slots = restored.getChildWithName("SUITE_AB");
            const auto locks = restored.getChildWithName("LOCKED_PARAMS");
            const bool hadProgram = restored.hasProperty("suiteProgram");
            const int savedProgram = static_cast<int>(restored.getProperty("suiteProgram", 0));
            const auto savedLabel = restored.getProperty("presetLabel").toString();
            const bool savedFactory = restored.hasProperty("presetFactory")
                ? static_cast<bool>(restored.getProperty("presetFactory"))
                : false;
            const bool savedA = restored.getProperty("abActive", "A").toString() != "B";
            const bool savedEdited = static_cast<bool>(restored.getProperty("presetEdited", false));
            const auto savedScale = static_cast<float>(restored.getProperty("editorScale", editorScale_.load()));
            editorScale_.store(std::clamp(savedScale, EditorContent::kMinScale, EditorContent::kMaxScale));
            restored.removeChild(restored.getChildWithName("SUITE_AB"), nullptr);
            restored.removeChild(restored.getChildWithName("LOCKED_PARAMS"), nullptr);
            for (const char* property : { "suiteProgram", "abActive", "presetLabel", "presetFactory", "presetEdited", "editorScale" }) {
                restored.removeProperty(property, nullptr);
            }
            undo_.suspend();
            parameters.replaceState(restored);
            // replaceState skips a bool whose snapped value already matches, so a raw host value such as 0.6 stays.
            for (auto* parameter : getParameters())
                if (dynamic_cast<juce::AudioParameterBool*>(parameter) != nullptr && parameter->getValue() != std::round(parameter->getValue()))
                    parameter->setValue(std::round(parameter->getValue()));
            syncParametersToCore();
            syncEnvelopePointsToCore();
            ++stateVersion_;
            undo_.resume();
            currentProgram_ = juce::jlimit(0, std::max(0, getNumPrograms() - 1), savedProgram);
            programApplied_ = true;
            presetIsFactory_ = hadProgram && savedFactory;
            presetEdited_ = savedEdited;
            presetLabel_ = savedLabel.isNotEmpty() ? savedLabel : (presetIsFactory_ ? getProgramName(currentProgram_) : juce::String("Session"));
            if (slots.isValid() && slots.getNumChildren() >= 2) {
                ab_.setSlots(slots.getChild(0).createCopy(), slots.getChild(1).createCopy(), savedA);
            } else {
                ab_.reset(slotState());
            }
            {
                const std::lock_guard<std::mutex> guard(lockMutex_);
                lockedParams_.clear();
                if (locks.isValid()) {
                    for (int i = 0; i < locks.getNumChildren(); ++i) {
                        const auto id = locks.getChild(i).getProperty("id").toString();
                        if (id.isNotEmpty() && parameters.getParameter(id) != nullptr) {
                            lockedParams_.insert(id);
                        }
                    }
                }
            }
            ++lockVersion_;
        }
    }
}

bool OpenGlitchFXProcessor::isParamLocked(const juce::String& paramId) const {
    const std::lock_guard<std::mutex> guard(lockMutex_);
    return lockedParams_.count(paramId) != 0;
}

void OpenGlitchFXProcessor::setParamLocked(const juce::String& paramId, bool locked) {
    {
        const std::lock_guard<std::mutex> guard(lockMutex_);
        if (locked) {
            if (parameters.getParameter(paramId) != nullptr) {
                lockedParams_.insert(paramId);
            }
        } else {
            lockedParams_.erase(paramId);
        }
    }
    ++lockVersion_;
}

void OpenGlitchFXProcessor::unlockAllParams() {
    {
        const std::lock_guard<std::mutex> guard(lockMutex_);
        lockedParams_.clear();
    }
    ++lockVersion_;
}

bool OpenGlitchFXProcessor::hasAnyLockedParams() const {
    const std::lock_guard<std::mutex> guard(lockMutex_);
    return !lockedParams_.empty();
}

std::vector<std::pair<juce::String, float>> OpenGlitchFXProcessor::snapshotLockedParameters() const {
    std::vector<std::pair<juce::String, float>> snapshot;
    const std::lock_guard<std::mutex> guard(lockMutex_);
    snapshot.reserve(lockedParams_.size());
    for (const auto& id : lockedParams_) {
        if (auto* param = parameters.getParameter(id)) {
            snapshot.emplace_back(id, param->getValue());
        }
    }
    return snapshot;
}

void OpenGlitchFXProcessor::restoreLockedParameters(const std::vector<std::pair<juce::String, float>>& lockedValues) {
    for (const auto& [id, normalized] : lockedValues) {
        if (auto* param = parameters.getParameter(id)) {
            param->setValueNotifyingHost(normalized);
        }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new OpenGlitchFXProcessor();
}
