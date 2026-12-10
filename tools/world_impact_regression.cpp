#include "course/RailCombatImpactMarks.h"
#include "course/RailPrimaryKillPresentation.h"
#include <cstdio>
#include <cstdlib>
#include <limits>

using namespace RailCombatImpact;
static void Require(bool condition,const char* text) {
    if(!condition) {std::fprintf(stderr,"FAIL: %s\n",text);std::exit(1);}
}
static Mark Ground(uint64_t seed,ge3::Vector3 p={}) {
    Mark m;m.owner=UINT32_MAX;m.seed=seed;m.origin=p;m.normal={0,2,0};
    m.kind=Kind::kSand;m.radius=1.15f;return m;
}
int main() {
    Marks marks;
    Require(marks.AddWorld(Ground(1)),"valid ground contact");
    Require(marks.Items()[0].normal.y==1,"normalize contact normal");
    Require(!marks.AddWorld(Ground(1)),"duplicate contact ignored");
    marks.Advance(.15f);
    Require(marks.AddWorld(Ground(2,{.1f,0,0})) && marks.Items().size()==1 && marks.Items()[0].age==0,
        "nearby sustained fire refreshes one patch");
    auto wall=Ground(3);wall.normal={0,0,-1};wall.kind=Kind::kRock;
    Require(marks.AddWorld(wall) && marks.Items().size()==2,"wall must not merge into floor");
    Mark cart;cart.owner=kCartOwnerId;cart.seed=100;cart.kind=Kind::kCart;marks.Add(cart);
    for(uint64_t i=4;i<100;++i)Require(marks.AddWorld(Ground(i,{float(i)*3,0,0})),"bounded world mark insertion");
    Require(marks.Items().size()==9,"at most eight world patches alongside combat marks");
    Require(std::any_of(marks.Items().begin(),marks.Items().end(),[](const auto& m){return m.seed==100 && m.owner==kCartOwnerId;}),
        "world mark pressure cannot evict cart feedback");
    auto invalid=Ground(101);invalid.origin.x=std::numeric_limits<float>::quiet_NaN();
    Require(!marks.AddWorld(invalid),"nonfinite contact ignored");
    invalid=Ground(102);invalid.normal={};Require(!marks.AddWorld(invalid),"zero normal ignored");
    marks.Advance(kWorldLifetimeSeconds);
    Require(std::none_of(marks.Items().begin(),marks.Items().end(),[](const auto& m){return WorldSurface(m.kind);}),"world marks expire");
    Require(TerrainSurface({0,1,0})==Kind::kSand && TerrainSurface({1,0,0})==Kind::kRock,"terrain material follows slope blend");
    marks.Reset();Require(marks.Items().empty(),"retry clears marks");
    RailPrimaryKillPresentation arrivals;
    WeaponFeedbackEvent hit;hit.sequence=hit.shotId=1;
    hit.hitKind=RailAimHitKind::kProceduralTerrain;hit.damageType=WeaponDamageType::kEnergy;hit.blocked=true;
    arrivals.QueueFeedback(hit,90,.08f,.18f);
    Require(arrivals.TakeArrivals().empty(),"scorch must wait for visible bolt arrival");
    arrivals.Update(.04f);Require(arrivals.TakeArrivals().empty(),"flight still pending");
    arrivals.Update(.05f);Require(arrivals.TakeArrivals().size()==1,"terrain contact arrives exactly once");
    arrivals.QueueFeedback(hit,90,.08f,.18f);arrivals.Update(.1f);
    Require(arrivals.TakeArrivals().empty(),"replayed terrain feedback cannot create another mark");

    WeaponFeedbackEvent prop=hit;
    prop.sequence=prop.shotId=2; prop.hitKind=RailAimHitKind::kObstacle;
    arrivals.QueueFeedback(prop,50,.08f,.18f);
    Require(arrivals.TakeArrivals().empty(),"obstacle dust must wait for the visible primary shot");
    arrivals.Update(.081f);
    const auto contacts=arrivals.TakeArrivals();
    Require(contacts.size()==1 && contacts.front().event.shotId==2,"a blocked zero-damage obstacle produces one arrival");

    Require(marks.AddWorld(Ground(1)) && marks.AddPrimaryDust(1,{0,0,0},{0,2,0},{0,-1,0},true),
        "one floor contact can own both an afterglow and a dust burst");
    Require(!marks.AddPrimaryDust(1,{0,0,0},{0,1,0},{0,-1,0},true) &&
        !marks.AddPrimaryDust(3,{.1f,0,0},{0,1,0},{0,-1,0},true),"duplicate and tightly grouped hits do not fill the view with dust");
    Require(marks.AddPrimaryDust(2,{0,0,0},{0,0,-2},{0,0,1},false),"an obstacle can emit dust without a second scorch");
    const auto floorBirth=marks.PrimaryDust()[0].Puff(0);
    marks.Advance(.08f);
    const auto floor=marks.PrimaryDust()[0].Puff(0), face=marks.PrimaryDust()[1].Puff(0);
    Require(floor.center.y>floorBirth.center.y && floor.radius>floorBirth.radius && floor.opacity>.1f && face.center.z<0.0f && face.opacity>.1f,
        "dust lifts off the correct surface and grows into a small puff");
    marks.Advance(.24f);
    Require(marks.PrimaryDust().empty() && marks.Items().size()==1,"dust expires while the existing afterglow keeps its own lifetime");
    for(uint64_t i=10;i<25;++i)marks.AddPrimaryDust(i,{float(i),0,0},{0,1,0},{0,-1,0},true);
    Require(marks.PrimaryDust().size()==8 && marks.Items().size()==1,"dust capacity never evicts an afterglow");
    marks.Reset();
    Require(marks.PrimaryDust().empty(),"retry clears dust along with the marks");
    std::puts("PASS: merging, facing, capacity, combat priority, validation, expiry, classification, retry reset, visible arrival");
}
