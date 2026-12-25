#pragma once

#include <vector>

struct BPMChange {
    double beat = 0.0;
    double bpm = 60.0;
    double time = 0.0;

    double BeatToTime(double b) const;
    double TimeToBeat(double t) const;
};

using BPMChanges = std::vector<BPMChange>;

class TimingData {
   public:
    TimingData();

    const BPMChanges& GetBPMChanges() const { return bpmChanges; }

    double GetOffset() const;
    void SetOffset(double newOffset);

    void AddOrReplaceBPMChange(double beat, double bpm);
    void RemoveBPMChange(double beat);

    double BeatToTime(double beat) const;
    double TimeToBeat(double time) const;

   private:
    BPMChanges bpmChanges;

    // Offset of audio start relative to beat 0
    double offset = 0;

    // Get the earliest BPM change with beat >= the given beat, or
    // end() if there is none.
    BPMChanges::iterator FindWithBeatGEQ(double beat);
    // Get the latest BPM change with beat <= the given beat, or
    // begin() if there is none.
    BPMChanges::const_iterator FindWithBeatLEQ(double beat) const;
    // Get the latest BPM change with time <= the given time, or
    // begin() if there is none.
    BPMChanges::const_iterator FindWithTimeLEQ(double time) const;

    void UpdateTimes(BPMChanges::iterator start);
};