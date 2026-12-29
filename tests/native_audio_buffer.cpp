#include "../tools/native/audio/pcm_buffer.h"
#include <cassert>
#include <cmath>
#include <vector>
int main() {
    Retuned::PcmBuffer queue;
    queue.Configure(32000,2,3200);
    std::vector<int16_t> packet(160*2,12000), output(160*2);
    for(int i=0;i<19;++i) { queue.Push(packet); queue.Render(output); for(auto s:output)assert(s==0); }
    assert(queue.Underruns()==0 && queue.Buffered()==3040);
    queue.Push(packet);queue.Render(output);
    assert(output.front()==0 && output.back()>11000 && queue.Buffered()==3040);
    for(int i=0;i<200;++i){queue.Push(packet);queue.Render(output);assert(queue.Buffered()==3040);}
    int16_t last=output.back();
    for(int i=0;i<25;++i) {
        queue.Render(output);
        for(size_t j=0;j<output.size();j+=2){assert(std::abs(int(output[j])-last)<=100);last=output[j];}
    }
    assert(queue.Underruns()==1 && queue.Buffered()==0 && last==0);
    for(int i=0;i<20;++i) queue.Push(packet);
    queue.Render(output);assert(output.front()==0 && output.back()>11000);
    queue.Flush();assert(queue.Buffered()==0);
    queue.Render(output);for(auto s:output)assert(s==0);
    // Ring wrap, irregular delivery and callback sizes must preserve channel order.
    queue.Configure(32000,2,1600);
    std::vector<int16_t> coded(160*2);
    for(size_t i=0;i<coded.size();i+=2){coded[i]=1234;coded[i+1]=-2345;}
    for(int i=0;i<10;++i)queue.Push(coded);
    std::vector<int16_t> shortOutput(80*2);
    for(int i=0;i<2000;++i){
        if(i%2==0)queue.Push(coded);
        queue.Render(shortOutput);
        if(i>3)for(size_t j=0;j<shortOutput.size();j+=2)assert(shortOutput[j]==1234 && shortOutput[j+1]==-2345);
    }
    assert(queue.Underruns()==0);
    std::vector<int16_t> overflow(40000,42);queue.Push(overflow);
    assert(queue.Buffered()<=8000);
    // A full ring skips once, back to the target, and cross-fades from the last output.
    assert(queue.Buffered()==1600 && queue.Overflows()==1 && queue.DroppedFrames()>0);
    queue.Render(output);assert(std::abs(int(output.front())-1234)<=20 && std::abs(int(output[1])+2345)<=20);
    for(size_t j=2;j<output.size();j+=2)assert(std::abs(int(output[j])-int(output[j-2]))<=20);
    assert(output[output.size()-2]>=41 && output.back()<=42 && queue.DroppedFrames()>=20000-1600 && queue.Underruns()==0);
    // A device that stops reading for 0.4 s: no step in a sine, a skip per 200 ms, then steady.
    {
        Retuned::PcmBuffer ring;ring.Configure(32728,2,3273);
        double phase=0;int last=0,worst=0;std::vector<int16_t> block,heard(512*2);
        const auto push=[&](int frames){block.resize(frames*2);for(int i=0;i<frames;++i){block[2*i]=block[2*i+1]=int16_t(12000*std::sin(phase));phase+=2*3.14159265358979*440/32728;}ring.Push(block);};
        // Sixty refreshes a second, each with the 160-frame DSP packets that came due.
        double pushAt=0,renderAt=0,tick=0,due=1310720;
        for(int pushes=0;pushes<2400;){
            if(pushAt<=renderAt){int packets=0;for(tick+=268111856.0/60;tick>=due;due+=1310720)++packets;push(160*packets);pushAt+=1.0/60;++pushes;}
            else{
                if(renderAt<10||renderAt>10.4){ring.Render(heard);for(size_t j=0;j<heard.size();j+=2){if(renderAt>1)worst=std::max(worst,std::abs(heard[j]-last));last=heard[j];}}
                renderAt+=512.0/32728;
            }
        }
        // 440 Hz at 12000 moves at most 1014 a sample; the splice stays near that.
        assert(worst<1400 && ring.Overflows()==2 && ring.Underruns()==0 && ring.Buffered()<2*3273);
        assert(ring.PushedFrames()>0 && ring.RenderedFrames()>0 && ring.ClippedSamples()==0);
        std::vector<int16_t> rails{32767,-32768,100,-100};ring.Push(rails);assert(ring.ClippedSamples()==2);
    }
    queue.Configure(32000,6,3200);std::vector<int16_t> surround(3200*6,16000);
    queue.Push(surround);queue.Render(surround);assert(queue.Buffered()==0);
    queue.Render(surround);assert(queue.Underruns()==1);
}
