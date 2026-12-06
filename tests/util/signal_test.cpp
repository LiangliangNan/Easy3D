// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>
#include <easy3d/util/signal.h>
using namespace easy3d;
int main() { return test::run("signal connections, forwarding and disconnect",[] {
    Signal<int> signal,forward;int total=0,other=0;
    const int first=signal.connect([&](int v){total+=v;});
    signal.connect(&forward);forward.connect([&](int v){other+=v;});
    signal.send(3);test::require(total==3 && other==3,"signal delivery differs");
    signal.disconnect(first);signal.send(2);test::require(total==3 && other==5,"disconnect failed");
    forward.disconnect_all();signal.send(1);test::require(other==5,"disconnect_all failed");
    Signal<int> copy(signal);copy.send(7);test::require(other==5,"copied signal retained connections");

    // a slot may disconnect itself while the signal is being emitted: the emission must not
    // iterate the map it is mutating
    Signal<int> reentrant;int count=0;int self=-1;
    self=reentrant.connect([&](int v){count+=v;reentrant.disconnect(self);});
    reentrant.connect([&](int v){count+=10*v;});
    reentrant.connect([&](int v){count+=100*v;});
    reentrant.send(1);test::require(count==111,"a self-disconnecting slot broke the emission");
    reentrant.send(1);test::require(count==221,"a disconnected slot was invoked again");

    // the same for a targeted emission
    Signal<> solo;int hits=0;int id=-1;
    id=solo.connect([&](){++hits;solo.disconnect(id);});
    solo.emit_for(id);solo.emit_for(id);
    test::require(hits==1,"emit_for() re-invoked a slot that disconnected itself");
}); }
