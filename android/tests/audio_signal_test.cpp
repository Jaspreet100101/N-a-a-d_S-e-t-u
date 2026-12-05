#include "audio_signal.hpp"
#include <array>
#include <cassert>
#include <iostream>
int main() {
    naad::Tone tone;
    std::array<int16_t, 48000 * 2> samples{};
    tone.render(samples.data(),48000,2,48000);
    for (int i=0;i<48000;i++) assert(samples[2*i]==samples[2*i+1]);
    assert(naad::peak(samples.data(),samples.size()) >= 2600);
    assert(naad::peak(samples.data(),samples.size()) <= 2622);
    int crossings=0;
    for (int i=1;i<48000;i++) if(samples[2*i-2]<=0 && samples[2*i]>0) crossings++;
    assert(crossings==400);
    int16_t extrema[]={0,32767,-32768}; assert(naad::peak(extrema,3)==32768);
    tone.reset(); std::array<int16_t,240> first{}; tone.render(first.data(),120,2,48000);
    for(int i=0;i<240;i++) assert(first[i]==samples[i]);
    std::cout << "Audio signal tests passed: frequency, stereo, gain, peak, reset\n";
}
