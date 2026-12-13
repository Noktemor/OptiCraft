#include "utils/concurrency/Mpmc_Queue.h"
#include <cstdlib>
#include <new>
#include <memory>
#include <iostream>
static bool fail=false;
void* operator new(size_t n){if(fail)throw std::bad_alloc();if(void* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void operator delete(void* p)noexcept{std::free(p);}void operator delete(void* p,size_t)noexcept{std::free(p);}
template<class Q,class T> void push(Q& q,T& v){if constexpr(requires{q.push_retained(v);})q.push_retained(v);else q.push(std::move(v));}
int main(){Mpmc_Queue<std::unique_ptr<int>> q(2);int accepted=0,retained=0;for(int i=0;i<10000;++i){auto v=std::make_unique<int>(i);fail=true;try{push(q,v);++accepted;}catch(const std::bad_alloc&){fail=false;retained=v&&*v==i;if(retained){push(q,v);++accepted;}break;}fail=false;}
 int count=0;bool order=true;std::unique_ptr<int> out;while(q.try_pop(out)){order&=out&&*out==count;++count;}std::cout<<"retained="<<retained<<" received="<<count<<" accepted="<<accepted<<" order="<<order<<'\n';return !(retained&&count==accepted&&order);}
