#pragma once
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>
#include <immintrin.h>
namespace ip {
// Runs index ranges across a fixed worker team. Bodies must write per index, so
// which worker takes which range never changes the result. Workers spin briefly
// because a step runs many short loops, then sleep until the next step.
class WorkerPool {
    using Call=void(*)(void*,unsigned,unsigned);
    std::vector<std::thread> workers;std::mutex mutex;std::condition_variable wake;
    std::atomic<uint64_t> generation{0};std::atomic<unsigned> active{0},next{0};
    Call call=nullptr;void* context=nullptr;unsigned total=0,grain=1;bool stopping=false;
    void work(){for(;;){unsigned begin=next.fetch_add(grain);if(begin>=total)return;call(context,begin,std::min(begin+grain,total));}}
    void loop(){uint64_t seen=0;for(;;){
        for(int spin=0;spin<2000 && generation.load(std::memory_order_acquire)==seen;++spin)_mm_pause();
        if(generation.load(std::memory_order_acquire)==seen){std::unique_lock<std::mutex> lock(mutex);wake.wait(lock,[&]{return generation.load()!=seen;});}
        seen=generation.load(std::memory_order_acquire);if(stopping)return;work();active.fetch_sub(1,std::memory_order_release);}}
    void publish(){std::lock_guard<std::mutex> lock(mutex);generation.fetch_add(1,std::memory_order_release);wake.notify_all();}
    void stop(){if(workers.empty())return;stopping=true;publish();for(auto& w:workers)w.join();workers.clear();stopping=false;}
public:
    ~WorkerPool(){stop();}
    unsigned count()const{return unsigned(workers.size())+1;}
    // The calling thread is the first member of the team.
    void resize(unsigned threads){threads=std::max(1u,threads);if(threads==count())return;stop();
        for(unsigned i=1;i<threads;++i)workers.emplace_back([this]{loop();});}
    template<class Body> void run(unsigned size,unsigned chunk,Body&& body){
        if(workers.empty() || size<=chunk){if(size)body(0u,size);return;}
        call=[](void* c,unsigned begin,unsigned end){(*static_cast<std::remove_reference_t<Body>*>(c))(begin,end);};context=&body;
        total=size;grain=chunk;next.store(0);active.store(unsigned(workers.size()));publish();work();
        while(active.load(std::memory_order_acquire))_mm_pause();
    }
};
}
