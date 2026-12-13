// Linux regression: inject a real pthread_create failure after a worker has
// started, exercising std::thread and the production Render_Worker_Pool ctor.
#include "utils/concurrency/Render_Worker_Pool.h"
#include <dlfcn.h>
#include <pthread.h>
#include <cerrno>
#include <atomic>
#include <iostream>
#include <system_error>
#include <array>
static std::atomic<int> fail_after{-1};
extern "C" int pthread_create(pthread_t* t,const pthread_attr_t* a,void*(*f)(void*),void* x) noexcept {
    using Fn=int(*)(pthread_t*,const pthread_attr_t*,void*(*)(void*),void*);
    static const auto real=reinterpret_cast<Fn>(dlsym(RTLD_NEXT,"pthread_create"));
    int n=fail_after.load();
    if(n>=0 && fail_after.fetch_sub(1)==0)return EAGAIN;
    return real(t,a,f,x);
}
int main(){
    int caught=0;
    for(int i=0;i<100;++i){
        fail_after=i%2; // fail the first or second worker creation
        try{Render_Worker_Pool pool(2);}catch(const std::system_error&){++caught;}
        fail_after=-1;
    }
    std::cout<<"constructor_failures_recovered="<<caught<<"/100\n";
    Render_Worker_Pool pool(2);std::array<std::atomic<int>,1000> seen{};
    pool.parallel_for(seen.size(),1,[&](size_t i){++seen[i];});
    bool ok=true;for(auto& count:seen)ok &= count.load()==1;
    std::cout<<"subsequent_pool_dispatch="<<ok<<'\n';return caught!=100||!ok;
}
