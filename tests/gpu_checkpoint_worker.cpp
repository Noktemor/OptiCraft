#include "rendering/vulkan/streaming/BoundedPersistenceWorker.h"
#include <atomic>
#include <cassert>
#include <iostream>
#include <future>
#include <stdexcept>
using namespace OptiCraft::Vulkan;
struct Job { mutable std::atomic<int> calls{0}; int failures=0; std::shared_future<void> gate; };
bool write(const Job& j){int n=++j.calls;if(j.gate.valid())j.gate.wait();if(n<=j.failures)throw std::runtime_error("injected write failure");return true;}
int main(){using W=BoundedPersistenceWorker<Job,2>; W w(write);int passed=0;
 auto check=[&](bool ok){assert(ok);++passed;};
 auto a=std::make_shared<Job>();std::promise<void> gate;a->gate=gate.get_future().share();
 check(w.submit(0,a));auto future=std::async(std::launch::async,[&]{return w.settle(0,a,[]{return true;});});
 check(future.wait_for(std::chrono::milliseconds(20))==std::future_status::timeout);gate.set_value();check(future.get());check(a->calls==1);check(w.poll(0)==W::State::Empty);
 auto b=std::make_shared<Job>();b->failures=1;check(w.submit(0,b));check(w.settle(0,b,[]{return true;}));check(b->calls==2);
 auto c=std::make_shared<Job>();c->failures=2;check(w.submit(0,c));check(!w.settle(0,c,[]{return true;}));check(c->calls==2);check(w.settle(0,c,[]{return true;}));check(c->calls==3);
 auto d=std::make_shared<Job>();auto e=std::make_shared<Job>();check(w.submit(0,d));check(w.submit(1,e));check(w.settle(0,d,[]{return true;}));check(w.settle(1,e,[]{return true;}));check(d->calls==1&&e->calls==1);
 check(w.wait(2)==W::State::Empty);check(!w.settle(2,d,[]{return true;}));
 auto stale=std::make_shared<Job>();stale->failures=1;check(w.submit(0,stale));check(!w.settle(0,stale,[]{return false;}));check(stale->calls==1);
 std::cout<<passed<<"/23 worker checkpoint checks passed\n";}
