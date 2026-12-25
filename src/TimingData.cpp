#include "TimingData.h"

#include <algorithm>
#include <ranges>
#include <iostream>
#include <format>

static double BeatsToSeconds(double beats, double bpm) {
    return beats * 60.0 / bpm;
}

static double SecondsToBeats(double seconds, double bpm) {
    return seconds * bpm / 60.0;
}

double BPMChange::BeatToTime(double b) const {
    return time + BeatsToSeconds(b - beat, bpm);
}

double BPMChange::TimeToBeat(double t) const {
    return beat + SecondsToBeats(t - time, bpm);
}

TimingData::TimingData() {
    // Default BPM map for empty project
    bpmChanges.push_back(BPMChange{.beat = 0.0, .bpm = 120.0, .time = 0.0});
}

double TimingData::GetOffset() const { return offset; }

void TimingData::SetOffset(double newOffset) {
    offset = newOffset;
    UpdateTimes(bpmChanges.begin());
}

void TimingData::AddOrReplaceBPMChange(double beat, double bpm) {
    if (beat < 0.0 || bpm <= 0.0) {
        return;
    }
    BPMChanges::iterator it = FindWithBeatGEQ(beat);
    if (it != bpmChanges.end() && it->beat == beat) {
        // Overwrite existing BPM change
        it->bpm = bpm;
        UpdateTimes(it);
    } else {
        // Insert new BPM change
        it = bpmChanges.insert(it, {.beat = beat, .bpm = bpm});
        UpdateTimes(it);
    }
}

void TimingData::RemoveBPMChange(double beat) {
    if (beat == 0.0) {
        // We shouldn't remove the start BPM
        return;
    }
    BPMChanges::iterator it = FindWithBeatGEQ(beat);
    if (it != bpmChanges.end() && it->beat == beat) {
        it = bpmChanges.erase(it);
        UpdateTimes(it);
    }
}

double TimingData::BeatToTime(double beat) const {
    return FindWithBeatLEQ(beat)->BeatToTime(beat);
}

double TimingData::TimeToBeat(double time) const {
    return FindWithTimeLEQ(time)->TimeToBeat(time);
}

BPMChanges::iterator TimingData::FindWithBeatGEQ(double beat) {
    return std::ranges::lower_bound(bpmChanges, beat, {}, &BPMChange::beat);
}

BPMChanges::const_iterator TimingData::FindWithBeatLEQ(double beat) const {
    auto it = std::ranges::upper_bound(bpmChanges, beat, {}, &BPMChange::beat);
    return it == bpmChanges.begin() ? bpmChanges.begin() : it - 1;
}

BPMChanges::const_iterator TimingData::FindWithTimeLEQ(double time) const {
    auto it = std::ranges::upper_bound(bpmChanges, time, {}, &BPMChange::time);
    return it == bpmChanges.begin() ? bpmChanges.begin() : it - 1;
}

void TimingData::UpdateTimes(BPMChanges::iterator start) {
    if (start == bpmChanges.end()) return;

    BPMChanges::iterator it = start;
    if (it == bpmChanges.begin()) {
        it->time = -offset;
        ++it;
    }

    for (; it != bpmChanges.end(); ++it) {
        auto lastIt = it - 1;
        it->time = lastIt->BeatToTime(it->beat);
    }
}