#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#import <QuartzCore/QuartzCore.h>
#include <unistd.h>
#include "../src/winemetal/frame_present.h"
#include "../src/winemetal/frame_interpolation.h"
#include "../src/dxmt/dxmt_frame_interpolation.hpp"
#include "../src/util/util_cpu_fence.hpp"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <thread>
#include <vector>

struct Counts { std::atomic<unsigned> completed{0}, released{0}; };
struct Payload {
    dxmt::CpuFenceSignal latency;
    std::shared_ptr<Counts> counts;
    obj_handle_t presentation = 0;
    uint64_t generation = 0, frame = 0;
    id<MTLDrawable> realDrawable, generatedDrawable;
    dispatch_semaphore_t acquireEntered, acquireResume;
    id<MTLSharedEvent> conversionGate;
    id<MTLBuffer> input, readback;
    Payload(std::shared_ptr<Counts> counts) : counts(std::move(counts)) {}
};
static obj_handle_t handle(id value) { return reinterpret_cast<obj_handle_t>((__bridge void*)value); }
static void completed(void* context, bool, uint64_t) {
    ++static_cast<Payload*>(context)->counts->completed;
}
static void released(void* context) {
    auto payload=static_cast<Payload*>(context);
    if (payload->presentation) {
        uint32_t pending, reason; uint64_t real, generated; double rt, gt;
        if (!WMTFramePresentStatus(payload->presentation,payload->generation,payload->frame,
            &pending,&reason,&real,&generated,&rt,&gt)) {
            std::fputs("FAIL: latency payload released before admission retired\n",stderr);
            std::exit(1);
        }
    }
    ++payload->counts->released;
    delete payload;
}
static void require(bool value, const char* message) {
    if (!value) { std::fprintf(stderr,"FAIL: %s\n",message); std::exit(1); }
}

static void queued_lifetime() {
    using namespace dxmt;
    auto state=std::make_shared<FrameInterpolationState>();
    state->status.generation=2; state->status.queued_frame=3;
    state->status.pending=3; state->status.ready=true;
    state->status.phase=FrameInterpolationPhase::Queued;
    FrameInterpolationTicket failed,old,succeeded;
    for (auto ticket : {&failed,&old,&succeeded}) ticket->state=state;
    failed.generation=2; failed.frame=1;
    old.generation=1; old.frame=7;
    succeeded.generation=2; succeeded.frame=3;
    failed.finish(false,11);
    failed.finish(false,99); // duplicate completion must not retire twice
    old.finish(false,22);
    succeeded.finish(true,0);
    require(!state->status.pending && !state->status.ready && state->status.failed_generation==2 &&
        state->status.failed_frame==1 && state->status.error==11 &&
        state->status.phase==FrameInterpolationPhase::Failed,"late callbacks preserve generation failure");
    auto canceled=std::make_shared<FrameInterpolationState>();
    canceled->status.generation=3; canceled->status.queued_frame=1; canceled->status.pending=1;
    {
        FrameInterpolationTicket ticket;
        ticket.state=canceled; ticket.generation=3; ticket.frame=1;
    }
    require(!canceled->status.pending && canceled->status.phase==FrameInterpolationPhase::Canceled,
        "unencoded queued ticket retires on cancellation");
}


@interface TestFrameDrawable : NSObject<MTLDrawable> {
@public
    NSMutableArray *handlers;
    double target, presented;
    dispatch_semaphore_t scheduled;
    dispatch_semaphore_t handoffEntered, handoffResume;
}
@end
@implementation TestFrameDrawable
- (id)init { if ((self = [super init])) { handlers = [NSMutableArray array]; scheduled = dispatch_semaphore_create(0); } return self; }
- (NSUInteger)drawableID { return 1; }
- (CFTimeInterval)presentedTime { return presented; }
- (void)addPresentedHandler:(MTLDrawablePresentedHandler)handler { [handlers addObject:[handler copy]]; }
- (void)presentAtTime:(CFTimeInterval)time { target = time; dispatch_semaphore_signal(scheduled); }
- (void)present {
    if (handoffEntered) {
        dispatch_semaphore_signal(handoffEntered);
        dispatch_semaphore_wait(handoffResume, DISPATCH_TIME_FOREVER);
    }
    [self presentAtTime:CACurrentMediaTime()];
}
- (void)presentAfterMinimumDuration:(CFTimeInterval)duration { [self presentAtTime:duration]; }
- (void)finish {
    presented = CACurrentMediaTime();
    NSArray *callbacks = [handlers copy]; [handlers removeAllObjects];
    for (MTLDrawablePresentedHandler callback in callbacks) callback(self);
}
@end
static bool valid_present(void *) { return true; }
// The production scheduler calls this double at the drawable boundary. Real
// Metal source/conversion buffers exercise submission and cross-queue ordering.
static void deferred_encode(void *context, obj_handle_t buffer, obj_handle_t *real, obj_handle_t *generated) {
    auto p=static_cast<Payload*>(context);
    ++p->counts->completed;
    if (p->acquireEntered) {
        dispatch_semaphore_signal(p->acquireEntered);
        dispatch_semaphore_wait(p->acquireResume, DISPATCH_TIME_FOREVER);
    }
    id<MTLCommandBuffer> cb=(__bridge id<MTLCommandBuffer>)reinterpret_cast<void*>(buffer);
    if (p->conversionGate) [cb encodeWaitForEvent:p->conversionGate value:1];
    if (p->input) {
        auto blit=[cb blitCommandEncoder];
        [blit copyFromBuffer:p->input sourceOffset:0 toBuffer:p->readback destinationOffset:0 size:4];
        [blit endEncoding];
    }
    *real=handle(p->realDrawable);
    *generated=handle(p->generatedDrawable);
    // Transfer one reference per drawable to the MRC production presenter.
    if (p->realDrawable) CFRetain((__bridge CFTypeRef)p->realDrawable);
    if (p->generatedDrawable) CFRetain((__bridge CFTypeRef)p->generatedDrawable);
}
static void deferred_presentation(id<MTLDevice> device) {
    id state=(__bridge_transfer id)reinterpret_cast<void*>(WMTFramePresentCreate());
    auto h=handle(state);
    auto queue=[device newCommandQueue];
    uint32_t pending, reason; uint64_t real, generated; double rt, gt;
    auto status=[&](uint64_t g,uint64_t f) {
        return WMTFramePresentStatus(h,g,f,&pending,&reason,&real,&generated,&rt,&gt);
    };
    WMTFramePresentReset(h,1);
    // Block acquisition, then commit two more sources. The original implementation
    // could not commit even the first source while its drawable wait was blocked.
    auto entered=dispatch_semaphore_create(0), resume=dispatch_semaphore_create(0);
    auto gate=[device newSharedEvent];
    std::shared_ptr<Counts> counts[3];
    for (int i=0;i<3;++i) {
        counts[i]=std::make_shared<Counts>();
        auto p=new Payload{counts[i]}; p->presentation=h; p->generation=1; p->frame=i+1;
        if (!i) { p->acquireEntered=entered; p->acquireResume=resume; p->conversionGate=gate; }
        require(WMTFramePresentAdmit(h,1,i+1),"deferred three-pair admission");
        auto cb=[queue commandBuffer];
        WMTFramePresentScheduleDeferred(h,handle(cb),1,i+1,.01,0,true,p,valid_present,released,deferred_encode);
        [cb commit]; [cb waitUntilCompleted];
        require(cb.status==MTLCommandBufferStatusCompleted,"source progresses without drawable availability");
        if (!i) require(dispatch_semaphore_wait(entered,dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC))==0,
            "deferred acquisition blocked after source GPU completion");
    }
    require(!WMTFramePresentAdmit(h,1,4) && !status(1,1) && pending==3,
        "blocked acquisition cannot recycle snapshots or relax admission");
    for (auto c:counts) require(c->released==0,"blocked pairs retain immutable inputs");
    auto resetReturned=dispatch_semaphore_create(0);
    std::thread resetting([&] { WMTFramePresentReset(h,2); dispatch_semaphore_signal(resetReturned); });
    require(dispatch_semaphore_wait(resetReturned,dispatch_time(DISPATCH_TIME_NOW,20*NSEC_PER_MSEC))!=0,
        "reset serializes with acquisition/conversion handoff");
    dispatch_semaphore_signal(resume);
    require(dispatch_semaphore_wait(resetReturned,dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC))==0,
        "reset accepts after acquisition without waiting for conversion GPU");
    resetting.join();
    require(counts[0]->released==0 && !status(1,1),"reset retains in-flight conversion inputs");
    gate.signaledValue=1;
    for (int i=0;i<1000 && (!counts[0]->released || !counts[1]->released || !counts[2]->released);++i) usleep(1000);
    for (auto c:counts) require(c->released==1,"stale deferred sources retire exactly once");
    require(status(1,1) && pending==0,"reset drains all bounded deferred admissions");

    // A reset before source completion must neither start conversion nor reuse
    // its payload. GPU completion is still required to retire the old inputs.
    auto sourceCounts=std::make_shared<Counts>();
    auto sourcePayload=new Payload{sourceCounts};
    require(WMTFramePresentAdmit(h,2,1),"admit reset before source completion");
    auto sourceGate=[device newSharedEvent]; auto gatedSource=[queue commandBuffer];
    [gatedSource encodeWaitForEvent:sourceGate value:1];
    WMTFramePresentScheduleDeferred(h,handle(gatedSource),2,1,.01,0,true,sourcePayload,
        valid_present,released,deferred_encode);
    [gatedSource commit]; WMTFramePresentReset(h,3);
    require(sourceCounts->released==0 && !status(2,1),"reset retains GPU-pending source");
    sourceGate.signaledValue=1; [gatedSource waitUntilCompleted];
    for (int i=0;i<1000 && !sourceCounts->released;++i) usleep(1000);
    require(sourceCounts->released==1 && sourceCounts->completed==0 && status(2,1),
        "stale source retires without acquiring or converting");

    // Converted pairs, including real-only fallback and missing-real recovery.
    for (uint64_t frame=4;frame<=6;++frame) {
        auto c=std::make_shared<Counts>(); auto p=new Payload{c};
        p->presentation=h; p->generation=3; p->frame=frame;
        TestFrameDrawable *r=frame==6 ? nil : [TestFrameDrawable new];
        TestFrameDrawable *g=frame==4 ? [TestFrameDrawable new] : nil;
        p->realDrawable=r; p->generatedDrawable=g;
        p->input=[device newBufferWithLength:4 options:MTLResourceStorageModeShared];
        auto readback=[device newBufferWithLength:4 options:MTLResourceStorageModeShared]; p->readback=readback;
        auto cb=[queue commandBuffer]; auto blit=[cb blitCommandEncoder];
        [blit fillBuffer:p->input range:NSMakeRange(0,4) value:0x5a]; [blit endEncoding];
        require(WMTFramePresentAdmit(h,3,frame),"deferred fallback admission");
        WMTFramePresentScheduleDeferred(h,handle(cb),3,frame,.01,0,true,p,valid_present,released,deferred_encode);
        [cb commit]; [cb waitUntilCompleted];
        if (r) {
            require(dispatch_semaphore_wait(r->scheduled,dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC))==0,
                "converted real handed off only after conversion completion");
            require(*static_cast<unsigned char*>(readback.contents)==0x5a,"source writes visible on conversion queue");
            if (g) {
                require(dispatch_semaphore_wait(g->scheduled,dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC))==0 && g->target<r->target,
                    "deferred generated-before-real order");
            }
            [r finish];
            if (g) { require(c->released==0,"reversed deferred callback retains snapshots"); [g finish]; }
        }
        for (int i=0;i<1000 && !c->released;++i) usleep(1000);
        require(c->released==1 && c->completed==1 && status(3,frame) && pending==0,
            "deferred converted or missing drawable retires payload exactly once");
        if (!r) require(reason==4,"deferred missing real records reason");
    }
    // Teardown cannot release a pending conversion or wait for occluded feedback.
    auto c=std::make_shared<Counts>(); auto p=new Payload{c};
    TestFrameDrawable *r=[TestFrameDrawable new]; p->realDrawable=r;
    require(WMTFramePresentAdmit(h,3,7),"deferred teardown admission");
    auto cb=[queue commandBuffer];
    WMTFramePresentScheduleDeferred(h,handle(cb),3,7,.01,0,true,p,valid_present,released,deferred_encode);
    [cb commit]; [cb waitUntilCompleted];
    require(dispatch_semaphore_wait(r->scheduled,dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC))==0,"deferred teardown handoff");
    WMTFramePresentReset(h,UINT64_MAX);
    require(c->released==1 && status(3,7) && pending==0,"teardown releases converted pair without display feedback");
    [r finish];
    require(c->released==1,"late deferred teardown feedback is harmless");
}
// Exercise the production scheduler with late display feedback. Feedback may
// retire resources, but must not move every following presentation deadline.
static void presentation_pacing(id<MTLDevice> device) {
    id state=(__bridge_transfer id)reinterpret_cast<void*>(WMTFramePresentCreate());
    auto h=handle(state);
    auto queue=[device newCommandQueue];
    WMTFramePresentReset(h,1);
    auto first=std::make_shared<Counts>(), second=std::make_shared<Counts>();
    TestFrameDrawable *r1=[TestFrameDrawable new], *g1=[TestFrameDrawable new];
    TestFrameDrawable *r2=[TestFrameDrawable new], *g2=[TestFrameDrawable new];
    auto submit=[&](uint64_t frame, TestFrameDrawable *r, TestFrameDrawable *g,
                    std::shared_ptr<Counts> counts) {
        require(WMTFramePresentAdmit(h,1,frame),"pacing admission");
        auto cb=[queue commandBuffer];
        WMTFramePresentSchedule(h,handle(cb),handle(r),handle(g),1,frame,.2,0,true,
            new Payload{counts},valid_present,released);
        [cb commit]; [cb waitUntilCompleted];
    };
    auto wait=[&](TestFrameDrawable *d) {
        require(dispatch_semaphore_wait(d->scheduled,dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC))==0,
            "paced drawable handed off");
    };
    auto warm=std::make_shared<Counts>();
    TestFrameDrawable *warmReal=[TestFrameDrawable new];
    submit(1,warmReal,nil,warm); wait(warmReal); [warmReal finish];
    submit(2,r1,g1,first); submit(3,r2,g2,second);
    wait(g1); wait(r1);
    usleep(60000);
    [g1 finish]; [r1 finish];
    wait(g2); wait(r2);
    require(r2->target-r1->target < .24,
        "late feedback must not shift the next planned real deadline");
    require(g2->target < r2->target,"recovered pacing preserves generated-before-real order");
    [g2 finish]; [r2 finish];
    for (int i=0;i<1000 && !second->released;++i) usleep(1000);
    require(warm->released==1 && first->released==1 && second->released==1,"paced pairs retire exactly once");

    // Miss the next midpoint while keeping its real deadline reachable.
    usleep(130000);
    auto late=std::make_shared<Counts>();
    TestFrameDrawable *r3=[TestFrameDrawable new], *g3=[TestFrameDrawable new];
    submit(4,r3,g3,late); wait(r3);
    require(r3->target-r2->target < .24,"missed midpoint preserves the real deadline");
    require(!g3->target,"missed midpoint falls back to the real frame");
    uint32_t pending, reason; uint64_t real, generated; double rt, gt;
    WMTFramePresentStatus(h,1,4,&pending,&reason,&real,&generated,&rt,&gt);
    require(reason==5 && late->released==0,"missed midpoint retains payload until real feedback");
    [r3 finish];
    for (int i=0;i<1000 && !late->released;++i) usleep(1000);
    require(late->released==1,"real fallback retires the unused generated payload");

    WMTFramePresentReset(h,2);
    double priorFeedback=0;
    for (uint64_t frame=1;frame<=2;++frame) {
        auto c=std::make_shared<Counts>(); TestFrameDrawable *r=[TestFrameDrawable new];
        require(WMTFramePresentAdmit(h,2,frame),"minimum-cadence admission");
        auto cb=[queue commandBuffer];
        WMTFramePresentSchedule(h,handle(cb),handle(r),0,2,frame,.01,.08,true,
            new Payload{c},valid_present,released);
        [cb commit]; [cb waitUntilCompleted]; wait(r);
        if (priorFeedback) require(r->target-priorFeedback >= .075,"saved minimum real cadence survives late feedback");
        usleep(20000); [r finish]; priorFeedback=r->presented;
        for (int i=0;i<1000 && !c->released;++i) usleep(1000);
        require(c->released==1,"minimum-cadence pair retires");
    }

    // Multi-second stall deltas must be clamped so presentation cannot freeze seconds ahead.
    WMTFramePresentReset(h,3);
    auto stall=std::make_shared<Counts>();
    TestFrameDrawable *stallReal=[TestFrameDrawable new], *stallGen=[TestFrameDrawable new];
    require(WMTFramePresentAdmit(h,3,1),"stall-clamp admission");
    auto stallBuf=[queue commandBuffer];
    const double beforeStall=CACurrentMediaTime();
    WMTFramePresentSchedule(h,handle(stallBuf),handle(stallReal),handle(stallGen),3,1,5.0,0,true,
        new Payload{stall},valid_present,released);
    [stallBuf commit]; [stallBuf waitUntilCompleted];
    wait(stallGen); wait(stallReal);
    require(stallReal->target-beforeStall < .45,"stall delta is clamped before scheduling target_real");
    [stallGen finish]; [stallReal finish];
    for (int i=0;i<1000 && !stall->released;++i) usleep(1000);
    require(stall->released==1,"stall-clamped pair retires");
}
static void presentation_lifetime(id<MTLDevice> device) {
    id state = (__bridge_transfer id)reinterpret_cast<void*>(WMTFramePresentCreate());
    auto h = handle(state);
    uint32_t pending=0, reason=0; uint64_t real=0, generated=0; double rt=0, gt=0;
    auto status=[&](uint64_t generation, uint64_t frame) {
        return WMTFramePresentStatus(h,generation,frame,&pending,&reason,&real,&generated,&rt,&gt);
    };
    require(status(0,0) && pending==0,"empty startup slots do not match (0,0)");
    WMTFramePresentReset(h,1);
    for (uint64_t i=1;i<=3;++i) require(WMTFramePresentAdmit(h,1,i),"presentation admission");
    require(!WMTFramePresentAdmit(h,1,4),"three-pair bound");
    WMTFramePresentReset(h,2);
    require(!WMTFramePresentAdmit(h,2,4) && !status(1,1) && pending==3,"reset retains canceled consumers");
    for (uint64_t i=1;i<=3;++i) WMTFramePresentCancel(h,1,i,2);
    require(status(1,1) && pending==0,"canceled pairs retire");
    require(!WMTFramePresentAdmit(h,1,5),"stale generation rejected");
    auto queue=[device newCommandQueue];
    auto stale=std::make_shared<Counts>();
    require(WMTFramePresentAdmit(h,2,5),"admit before stale reset");
    auto canceled=[queue commandBuffer];
    TestFrameDrawable *old=[TestFrameDrawable new];
    WMTFramePresentSchedule(h,handle(canceled),handle(old),0,2,5,.1,0,true,
        new Payload{stale},valid_present,released);
    WMTFramePresentReset(h,3);
    [canceled commit]; [canceled waitUntilCompleted];
    for (int i=0;i<1000 && !stale->released;++i) usleep(1000);
    require(stale->released==1 && status(2,5) && pending==0 && !old->target,"stale GPU completion never presents");
    auto missing=std::make_shared<Counts>();
    require(WMTFramePresentAdmit(h,3,6),"admit missing drawable");
    auto failed=[queue commandBuffer];
    WMTFramePresentSchedule(h,handle(failed),0,0,3,6,.1,0,true,new Payload{missing},valid_present,released);
    [failed commit]; [failed waitUntilCompleted];
    for (int i=0;i<1000 && !missing->released;++i) usleep(1000);
    require(missing->released==1 && status(3,6) && reason==4,"missing drawable retires payload");
    auto pair=std::make_shared<Counts>();
    auto fence=std::make_shared<dxmt::FrameLatencyFence>();
    fence->hold(1);
    auto payload=new Payload{pair};
    payload->latency.fence=fence; payload->latency.value=1;
    payload->presentation=h; payload->generation=3; payload->frame=7;
    require(WMTFramePresentAdmit(h,3,7),"admit generated pair");
    TestFrameDrawable *realDrawable=[TestFrameDrawable new], *generatedDrawable=[TestFrameDrawable new];
    auto buffer=[queue commandBuffer];
    WMTFramePresentSchedule(h,handle(buffer),handle(realDrawable),handle(generatedDrawable),3,7,.1,0,true,
        payload,valid_present,released);
    [buffer commit]; [buffer waitUntilCompleted];
    require(dispatch_semaphore_wait(realDrawable->scheduled,dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC))==0,
        "real frame scheduled");
    require(dispatch_semaphore_wait(generatedDrawable->scheduled,dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC))==0,
        "generated frame scheduled");
    require(generatedDrawable->target < realDrawable->target && !status(3,7),"generated target precedes newer real");
    require(fence->signaledValue()==0,"GPU completion does not release presentation latency");
    fence->signal(2); // A newer ordinary/SVP frame completes on the GPU.
    require(fence->signaledValue()==0,"ordinary GPU completion cannot overtake an older FG payload");
    [realDrawable finish]; // Deliberately reverse feedback callback order.
    require(pair->released==0 && !status(3,7) && fence->signaledValue()==0,
        "real feedback alone cannot release generated inputs or presentation latency");
    [generatedDrawable finish];
    for (int i=0;i<1000 && !pair->released;++i) usleep(1000);
    require(pair->released==1 && status(3,7) && pending==0 && real==1 && generated==1,
        "both feedback callbacks retire resources exactly once");
    fence->wait(1);
    require(status(3,7) && pending==0,"latency wait wakes only after admission is reusable");
    auto late=std::make_shared<Counts>();
    auto latePayload=new Payload{late};
    latePayload->latency.fence=fence; latePayload->latency.value=3;
    fence->hold(3);
    latePayload->presentation=h; latePayload->generation=3; latePayload->frame=8;
    require(WMTFramePresentAdmit(h,3,8),"admit delayed partner");
    auto delayed=[queue commandBuffer];
    TestFrameDrawable *lateReal=[TestFrameDrawable new], *lateGenerated=[TestFrameDrawable new];
    WMTFramePresentSchedule(h,handle(delayed),handle(lateReal),handle(lateGenerated),3,8,.5,0,true,
        latePayload,valid_present,released);
    [delayed commit]; [delayed waitUntilCompleted];
    require(dispatch_semaphore_wait(lateGenerated->scheduled,dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC))==0,
        "generated handed off before reset");
    WMTFramePresentReset(h,4);
    for (int i=0;i<1000 && !late->released;++i) usleep(1000);
    require(late->released==1 && status(3,8) && pending==0,"GPU-ready reset retires without occluded feedback");
    fence->wait(3);
    require(status(3,8) && pending==0,"reset releases existing latency wait after canceling admission");
    require(dispatch_semaphore_wait(lateReal->scheduled,dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC/2))!=0,
        "reset cancels scheduled real partner before handoff");
    [lateGenerated finish];
    require(late->released==1,"late driver callback cannot double-retire canceled resources");
    auto first=std::make_shared<Counts>(), second=std::make_shared<Counts>();
    require(WMTFramePresentAdmit(h,4,9) && WMTFramePresentAdmit(h,4,10),"admit ordered pairs");
    require(!WMTFramePresentAdmit(h,4,10),"duplicate identity rejected");
    auto firstBuffer=[queue commandBuffer], secondBuffer=[queue commandBuffer];
    TestFrameDrawable *firstReal=[TestFrameDrawable new], *secondReal=[TestFrameDrawable new];
    WMTFramePresentSchedule(h,handle(firstBuffer),handle(firstReal),0,4,9,.01,0,true,new Payload{first},valid_present,released);
    WMTFramePresentSchedule(h,handle(secondBuffer),handle(secondReal),0,4,10,.01,0,true,new Payload{second},valid_present,released);
    [secondBuffer commit]; [secondBuffer waitUntilCompleted];
    require(dispatch_semaphore_wait(secondReal->scheduled,dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_MSEC*20))!=0,
        "out-of-order GPU completion waits for older real");
    [firstBuffer commit]; [firstBuffer waitUntilCompleted];
    require(dispatch_semaphore_wait(firstReal->scheduled,dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC))==0,
        "older real scheduled first");
    [firstReal finish];
    require(dispatch_semaphore_wait(secondReal->scheduled,dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC))==0,
        "next pair follows actual real feedback");
    [secondReal finish];
    for (int i=0;i<1000 && !second->released;++i) usleep(1000);
    require(first->released==1 && second->released==1 && status(4,10) && pending==0,
        "reordered GPU completion and feedback drain the finite queue");

    auto handoff=std::make_shared<Counts>();
    require(WMTFramePresentAdmit(h,4,11),"admit handoff/reset overlap");
    auto handoffBuffer=[queue commandBuffer];
    TestFrameDrawable *handoffReal=[TestFrameDrawable new];
    handoffReal->handoffEntered=dispatch_semaphore_create(0);
    handoffReal->handoffResume=dispatch_semaphore_create(0);
    WMTFramePresentSchedule(h,handle(handoffBuffer),handle(handoffReal),0,4,11,.01,0,true,
        new Payload{handoff},valid_present,released);
    [handoffBuffer commit]; [handoffBuffer waitUntilCompleted];
    require(dispatch_semaphore_wait(handoffReal->handoffEntered,
        dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC))==0,"driver handoff entered");
    auto resetEntered=dispatch_semaphore_create(0), resetReturned=dispatch_semaphore_create(0);
    std::thread resetting([&] {
        dispatch_semaphore_signal(resetEntered);
        WMTFramePresentReset(h,5);
        dispatch_semaphore_signal(resetReturned);
    });
    dispatch_semaphore_wait(resetEntered,DISPATCH_TIME_FOREVER);
    require(dispatch_semaphore_wait(resetReturned,
        dispatch_time(DISPATCH_TIME_NOW,50*NSEC_PER_MSEC))!=0,
        "reset cannot overtake an in-progress driver handoff");
    dispatch_semaphore_signal(handoffReal->handoffResume);
    require(dispatch_semaphore_wait(resetReturned,
        dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC))==0,"reset returns after handoff");
    resetting.join();
    require(handoff->released==1 && status(4,11) && pending==0,
        "reset retires the handed-off payload without waiting for display feedback");
    [handoffReal finish];

    // A presented drawable whose callback never arrives must still release
    // admission, or Present waits on the latency fence forever.
    WMTFramePresentReset(h, 6);
    auto silent = std::make_shared<Counts>();
    require(WMTFramePresentAdmit(h, 6, 1), "admit drawable without feedback");
    auto silentBuffer = [queue commandBuffer];
    TestFrameDrawable *silentReal = [TestFrameDrawable new];
    WMTFramePresentSchedule(h, handle(silentBuffer), handle(silentReal), 0, 6, 1, .01, 0, true,
        new Payload{silent}, valid_present, released);
    [silentBuffer commit];
    [silentBuffer waitUntilCompleted];
    require(dispatch_semaphore_wait(silentReal->scheduled, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC)) == 0,
        "drawable without feedback is still handed off");
    require(silent->released == 0, "handoff waits for the feedback deadline");
    for (int i = 0; i < 2000 && !silent->released; ++i)
        usleep(1000);
    require(silent->released == 1 && status(6, 1) && pending == 0,
        "missing present callback retires admission");
    [silentReal finish];
    require(silent->released == 1, "late callback after the feedback deadline retires once");
}

int main() {
    queued_lifetime();
    auto accepted=std::make_shared<Counts>();
    auto rejected=std::make_shared<Counts>();
    @autoreleasepool {
        id<MTLDevice> device=MTLCreateSystemDefaultDevice();
        presentation_pacing(device);
        presentation_lifetime(device);
        deferred_presentation(device);
        require(WMTFrameInterpolationSupported(handle(device)),"device capability");
        WMTFrameInterpolationInfo info{WMTPixelFormatRGBA8Unorm,WMTPixelFormatRGBA8Unorm,
            WMTPixelFormatDepth32Float,WMTPixelFormatRGBA16Float,WMTPixelFormatRGBA8Unorm,256,144,256,144,0};
        WMTFrameInterpolationUsage usage{};
        // A previously used temporal scaler must not override fixed-mode inputs.
        auto sd=[MTLFXTemporalScalerDescriptor new];
        sd.colorTextureFormat=MTLPixelFormatRGBA8Unorm; sd.outputTextureFormat=MTLPixelFormatRGBA8Unorm;
        sd.depthTextureFormat=MTLPixelFormatDepth32Float; sd.motionTextureFormat=MTLPixelFormatRGBA16Float;
        sd.inputWidth=128; sd.inputHeight=72; sd.outputWidth=256; sd.outputHeight=144;
        auto scaler=[sd newTemporalScalerWithDevice:device];
        require(scaler!=nil,"create prior temporal scaler");
        auto linkedInfo=info; linkedInfo.scaler=handle(scaler);
        auto linkedRaw=WMTFrameInterpolationCreate(handle(device),&linkedInfo,&usage);
        id<MTLFXFrameInterpolator> linked=(__bridge_transfer id)reinterpret_cast<void*>(linkedRaw);
        require(linked && linked.inputWidth==256 && linked.inputHeight==144 && !usage.scaler_linked,
            "stale linked scaler cannot override the requested interpolation layout");
        auto raw=WMTFrameInterpolationCreate(handle(device),&info,&usage);
        require(raw!=0,"create interpolator");
        id fx=(__bridge_transfer id)reinterpret_cast<void*>(raw);
        auto texture=[&](MTLPixelFormat format, uint64_t flags) {
            auto d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format width:256 height:144 mipmapped:NO];
            d.usage=flags; d.storageMode=MTLStorageModePrivate;
            return [device newTextureWithDescriptor:d];
        };
        id<MTLTexture> color=texture(MTLPixelFormatRGBA8Unorm,usage.color);
        id<MTLTexture> previous=texture(MTLPixelFormatRGBA8Unorm,usage.color);
        id<MTLTexture> depth=texture(MTLPixelFormatDepth32Float,usage.depth);
        id<MTLTexture> motion=texture(MTLPixelFormatRGBA16Float,usage.motion);
        id<MTLTexture> output=texture(MTLPixelFormatRGBA8Unorm,usage.output);
        WMTFrameInterpolationTextures inputs{handle(color),handle(previous),handle(depth),handle(motion),0,handle(output),0};
        WMTFrameInterpolationProps props{1,1,0,0,1.f/30,.1f,100,60,256.f/144,true,false,false};
        id<MTLCommandQueue> queue=[device newCommandQueue];
        id<MTLCommandBuffer> buffer=[queue commandBuffer];
        auto invalid=inputs; invalid.output=invalid.color;
        auto bad=new Payload{rejected};
        require(!WMTFrameInterpolationEncode(handle(fx),handle(buffer),&invalid,&props,completed,released,bad),
            "reject aliased output");
        require(rejected->released==0 && rejected->completed==0,"rejected call preserves caller ownership");
        released(bad);
        std::vector<unsigned char> pixels(256*144*4,0);
        for (size_t i=3;i<pixels.size();i+=4) pixels[i]=255;
        std::vector<float> z(256*144,.5f);
        std::vector<unsigned char> zero_motion(256*144*8,0);
        NSMutableArray *uploads=[NSMutableArray array];
        auto blit=[buffer blitCommandEncoder];
        auto upload=[&](id<MTLTexture> target, const void* data, NSUInteger row) {
            auto staging=[device newBufferWithBytes:data length:row*144 options:MTLResourceStorageModeShared];
            [uploads addObject:staging];
            [blit copyFromBuffer:staging sourceOffset:0 sourceBytesPerRow:row sourceBytesPerImage:row*144
                sourceSize:MTLSizeMake(256,144,1) toTexture:target destinationSlice:0 destinationLevel:0
                destinationOrigin:MTLOriginMake(0,0,0)];
        };
        upload(color,pixels.data(),256*4);
        upload(previous,pixels.data(),256*4);
        upload(depth,z.data(),256*4);
        upload(motion,zero_motion.data(),256*8);
        [blit endEncoding];
        require(WMTFrameInterpolationEncode(handle(fx),handle(buffer),&inputs,&props,completed,released,
            new Payload{accepted}),"encode valid buffer");
        [buffer commit];
        [buffer waitUntilCompleted];
        require(buffer.status==MTLCommandBufferStatusCompleted,"GPU completion");
    }
    require(accepted->released==1 && accepted->completed==1,"completed payload retired exactly once");
    require(rejected->released==1 && rejected->completed==0,"rejected payload released only by caller");
    std::puts("native interpolation and presentation admission/reset/feedback ownership passed");
}
