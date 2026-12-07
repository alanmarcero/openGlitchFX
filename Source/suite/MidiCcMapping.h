#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <ranges>
#include <unordered_map>
#include <vector>

// MIDI changes the runtime value. The host parameter retains its value and automation.
class MidiCcMapping {
public:
    explicit MidiCcMapping(juce::AudioProcessorValueTreeState& state) : processor_(state.processor) {
        for (auto* parameter : processor_.getParameters()) {
            auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter);
            if (ranged == nullptr) continue;
            auto* raw = state.getRawParameterValue(ranged->paramID);
            if (raw == nullptr) continue;
            auto entry = std::make_unique<Entry>(*ranged, *raw);
            byId_.emplace(ranged->paramID, entry.get());
            byRaw_.emplace(raw, entry.get());
            entries_.push_back(std::move(entry));
        }
    }

    float valueFor(const std::atomic<float>* raw) const noexcept {
        if (raw == nullptr) return 0.0f;
        const auto found = byRaw_.find(raw);
        if (found != byRaw_.end()) {
            return found->second->effectiveValue();
        }
        return raw->load();
    }

    float valueFor(juce::StringRef id) const noexcept {
        if (const auto* entry = find(id))
            return entry->effectiveValue();
        return 0.0f;
    }

    void assignCc(juce::StringRef id, int cc) noexcept {
        if (auto* entry = find(id)) {
            entry->binding.store({ std::clamp(cc, -1, 127), kUnsetValue });
            revision_.fetch_add(1, std::memory_order_relaxed);
        }
    }

    int assignment(juce::StringRef id) const noexcept {
        if (const auto* entry = find(id))
            return entry->binding.load().cc;
        return -1;
    }

    bool hasMapping(int cc) const noexcept {
        if (cc < 0 || cc > 127) return false;
        return std::any_of(entries_.begin(), entries_.end(), [cc](const auto& entry) {
            return entry->binding.load().cc == cc;
        });
    }

    bool applyCc(int cc, int value) noexcept {
        if (cc < 0 || cc > 127) return false;
        const float normalized = static_cast<float>(std::clamp(value, 0, 127)) / 127.0f;
        bool applied = false;
        for (const auto& entry : entries_) {
            auto binding = entry->binding.load();
            if (binding.cc != cc) continue;
            const float mapped = entry->parameter.convertFrom0to1(normalized);
            if (entry->binding.compare_exchange_strong(binding, { cc, mapped }))
                applied = true;
        }
        if (applied) revision_.fetch_add(1, std::memory_order_relaxed);
        return applied;
    }

    std::uint32_t revision() const noexcept {
        return revision_.load(std::memory_order_relaxed);
    }

    void clearOverride(juce::StringRef id) noexcept {
        if (auto* entry = find(id))
            entry->clearOverride();
    }

    void clearPerformance() noexcept {
        for (const auto& entry : entries_)
            entry->clearOverride();
        revision_.fetch_add(1, std::memory_order_relaxed);
    }

    void writeState(juce::ValueTree& state) const {
        if (auto previous = state.getChildWithName("MidiCcMappings"); previous.isValid())
            state.removeChild(previous, nullptr);
        juce::ValueTree mappings("MidiCcMappings");
        for (const auto& entry : entries_) {
            const int cc = entry->binding.load().cc;
            if (cc < 0) continue;
            juce::ValueTree mapping("Mapping");
            mapping.setProperty("id", entry->parameter.paramID, nullptr);
            mapping.setProperty("cc", cc, nullptr);
            mappings.appendChild(mapping, nullptr);
        }
        if (mappings.getNumChildren() != 0)
            state.appendChild(mappings, nullptr);
    }

    void restoreState(const juce::ValueTree& state) {
        for (const auto& entry : entries_)
            entry->binding.store({ -1, kUnsetValue });
        for (const auto& mapping : state.getChildWithName("MidiCcMappings")) {
            if (!mapping.hasType("Mapping")) continue;
            const int cc = mapping.getProperty("cc", -1);
            if (cc < 0 || cc > 127) continue;
            assignCc(mapping.getProperty("id").toString(), cc);
        }
        revision_.fetch_add(1, std::memory_order_relaxed);
    }

    void addMenuItems(juce::PopupMenu& menu, juce::StringRef id, int firstId = 10000) const {
        const int selected = assignment(id);
        menu.addItem(firstId, "Unassigned", true, selected == -1);
        menu.addSeparator();
        for (int cc = 0; cc <= 127; ++cc)
            menu.addItem(firstId + cc + 1, "CC " + juce::String(cc), true, selected == cc);
    }

    bool applyMenuItem(juce::StringRef id, int selection, int firstId = 10000) {
        if (selection < firstId || selection > firstId + 128) return false;
        const auto* entry = find(id);
        if (entry == nullptr) return false;
        const int cc = selection - firstId - 1;
        if (entry->binding.load().cc != cc) {
            assignCc(id, cc);
            processor_.updateHostDisplay(juce::AudioProcessor::ChangeDetails{}.withNonParameterStateChanged(true));
        }
        return true;
    }

    void addValueMenuItems(juce::PopupMenu& menu, juce::StringRef id, std::vector<float>& values,
                           int firstId = 20000) const {
        values.clear();
        const auto* entry = find(id);
        if (entry == nullptr) return;
        auto& parameter = entry->parameter;
        const auto range = parameter.getNormalisableRange();
        const float currentNorm = parameter.convertTo0to1(entry->effectiveValue());

        auto addValue = [&](float norm) {
            const int itemId = firstId + static_cast<int>(values.size());
            values.push_back(norm);
            menu.addItem(itemId, parameter.getText(norm, 64), true, std::fabs(currentNorm - norm) < 1e-4f);
        };

        const bool isInt = dynamic_cast<juce::AudioParameterInt*>(&parameter) != nullptr
                           || dynamic_cast<juce::AudioParameterChoice*>(&parameter) != nullptr
                           || dynamic_cast<juce::AudioParameterBool*>(&parameter) != nullptr;
        const bool discreteFloat = !isInt && range.interval >= 1.0f && range.skew == 1.0f
                                   && (range.end - range.start) <= 32.0f * range.interval;
        if (isInt || discreteFloat) {
            const int lo = juce::roundToInt(range.start);
            const int hi = juce::roundToInt(range.end);
            const int count = hi - lo + 1;
            if (discreteFloat) {
                const int step = std::max(1, juce::roundToInt(range.interval));
                const int steps = (hi - lo) / step + 1;
                std::ranges::for_each(std::views::iota(0, steps), [&](int i) {
                    addValue(parameter.convertTo0to1(static_cast<float>(lo + i * step)));
                });
                return;
            }
            if (count <= 32) {
                std::ranges::for_each(std::views::iota(lo, hi + 1), [&](int v) {
                    addValue(parameter.convertTo0to1(static_cast<float>(v)));
                });
                return;
            }
            if (count <= 260) {
                const int step = count <= 130 ? 5 : 10;
                const int anchor = (lo == 0 && hi == 254) ? 127 : 0;
                int prev = lo - 1;
                auto pushInt = [&](int v) {
                    v = juce::jlimit(lo, hi, v);
                    if (v <= prev) return;
                    addValue(parameter.convertTo0to1(static_cast<float>(v)));
                    prev = v;
                };
                pushInt(lo);
                const int firstDisp = static_cast<int>(std::ceil(static_cast<double>(lo - anchor) / static_cast<double>(step))) * step;
                const int ticks = std::max(0, (hi - anchor - firstDisp + step - 1) / step);
                std::ranges::for_each(std::views::iota(0, ticks), [&](int i) {
                    pushInt(anchor + firstDisp + i * step);
                });
                pushInt(hi);
                return;
            }
        }
        std::ranges::for_each(std::views::iota(0, 21), [&](int i) {
            addValue(static_cast<float>(i) / 20.0f);
        });
    }

    bool applyValueMenuItem(juce::StringRef id, int selection, const std::vector<float>& values,
                            int firstId = 20000) {
        const int index = selection - firstId;
        if (index < 0 || index >= static_cast<int>(values.size())) return false;
        auto* entry = find(id);
        if (entry == nullptr) return false;
        entry->clearOverride();
        entry->parameter.beginChangeGesture();
        entry->parameter.setValueNotifyingHost(values[static_cast<size_t>(index)]);
        entry->parameter.endChangeGesture();
        return true;
    }

    void showMenu(juce::String id, juce::Component& anchor) {
        juce::PopupMenu menu;
        addMenuItems(menu, id);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor),
            [this, parameterId = std::move(id), safe = juce::Component::SafePointer<juce::Component>(&anchor)](int selection) {
                if (safe != nullptr) applyMenuItem(parameterId, selection);
            });
    }

    void showAllParametersMenu(juce::Component& anchor) {
        juce::PopupMenu menu;
        int option = 1;
        for (const auto& entry : entries_) {
            auto label = entry->parameter.getName(128);
            const int cc = entry->binding.load().cc;
            if (cc >= 0) label += " (CC " + juce::String(cc) + ")";
            menu.addItem(option++, label);
        }
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor),
            [this, safe = juce::Component::SafePointer<juce::Component>(&anchor)](int selection) {
                if (safe != nullptr && selection > 0 && selection <= static_cast<int>(entries_.size()))
                    showMenu(entries_[static_cast<size_t>(selection - 1)]->parameter.paramID, *safe);
            });
    }

private:
    static constexpr float kUnsetValue = std::numeric_limits<float>::quiet_NaN();

    struct Binding {
        int cc = -1;
        float value = kUnsetValue;
    };

    static_assert(std::atomic<Binding>::is_always_lock_free);

    struct Entry final : juce::AudioProcessorParameter::Listener {
        Entry(juce::RangedAudioParameter& param, const std::atomic<float>& host)
            : parameter(param), raw(host) {
            parameter.addListener(this);
        }
        ~Entry() override { parameter.removeListener(this); }

        void parameterValueChanged(int, float) override { clearOverride(); }
        void parameterGestureChanged(int, bool starting) override {
            if (starting) clearOverride();
        }

        void clearOverride() noexcept {
            auto previous = binding.load();
            while (std::isfinite(previous.value)
                && !binding.compare_exchange_weak(previous, { previous.cc, kUnsetValue })) {}
        }

        float effectiveValue() const noexcept {
            const float value = binding.load().value;
            return std::isfinite(value) ? value : raw.load();
        }

        juce::RangedAudioParameter& parameter;
        const std::atomic<float>& raw;
        std::atomic<Binding> binding{ Binding{} };
    };

    Entry* find(juce::StringRef id) const noexcept {
        const auto found = byId_.find(id);
        return found != byId_.end() ? found->second : nullptr;
    }

    juce::AudioProcessor& processor_;
    std::atomic<std::uint32_t> revision_{0};
    std::vector<std::unique_ptr<Entry>> entries_;
    std::map<juce::String, Entry*, std::less<>> byId_;
    std::unordered_map<const std::atomic<float>*, Entry*> byRaw_;
};
