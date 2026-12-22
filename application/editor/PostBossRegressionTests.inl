// Integration checks for the boss-relative bridge and actual rear weapons.
void TestBridgeEscapeInteraction(RegressionRunner& runner) {
    GameSessionSystem session;session.Initialize(GameSessionDefinition::RailShooterDefaults(),10000);session.Start(5000);
    runner.Expect(session.SetCourseLength(5400) && session.RegisterCheckpoint(5138,"BRIDGE ESCAPE") && session.State().checkpointDistance==5138,
        "runtime-authored escape checkpoints retain their actual distance beyond the former short-run finish");
    runner.Expect(!session.SetCourseLength(3800),"resolving a new finish cannot invalidate an existing checkpoint");
    for(std::int32_t fps:{30,60,120}) {
        const float dt=1.0f/fps;
        CourseSpawnRuntime runtime;RailBridgeEscape escape;escape.Begin(1000,{});
        bool sawRecoilBeforeImpact=false;
        bool sawImpactAfterRecoil=false;
        RailVeilModelPresentation gun;
        TwinShieldDronePose pose;pose.visible=true;pose.position={-10,10,990};pose.scale={3,3,3};
        const ge3::Vector3 impact{0,0,1160};
        for(std::int32_t i=0;i<fps*3 && !escape.GapOpen();++i) {
            escape.Tick(dt,1048,runtime);
            gun.UpdateBridge(pose,impact,escape.Age(),RailBridgeEscape::kFireSeconds);
            if(gun.Frame().recoil>.30f && !escape.GapOpen() && escape.RearWeight()>0)
                sawRecoilBeforeImpact=true;
            if(escape.GapOpen())sawImpactAfterRecoil=sawRecoilBeforeImpact && escape.RearWeight()==0 && escape.ImpactCutFlash()>.3f;
        }
        runner.Expect(sawImpactAfterRecoil,"bridge shot holds on the visible recoil before the flash cut opens the gap");
        for(std::int32_t i=0;i<fps*6 && !escape.Aiming();++i)escape.Tick(dt,1048,runtime);
        runner.Expect(escape.Aiming() && escape.Target()!=0 && runtime.Obstacles().size()==1,"escape presents one real release clamp after the camera turn");
        runner.Expect(escape.TimeScale()==.22f && !escape.OwnsControls(),"slow world time leaves aiming under player control");
        const auto frozen=escape;escape.Tick(0,1100,runtime);
        runner.Expect(std::abs(RailBridgeStructure::RampHeight(escape,1)+2.4f)<.001f,"the held deck visibly sags before the clamp is destroyed");
        const auto attached=RailBridgeStructure::Span(escape,0);
        runner.Expect(!attached.attached && attached.height<-15,"the main span sinks, tears, and falls before aiming begins");
        runner.Expect(escape.Age()==frozen.Age(),"paused escape freezes its authored clock");
        CourseActorDamageReceiver damage;WeaponHitRequest request;
        request.shotId=1;request.targetActorId=escape.Target();request.hitKind=RailAimHitKind::kObstacle;
        request.rayOrigin={0,0,0};request.rayDirection={0,0,1};request.hitPoint={0,0,10};
        request.hitNormal={0,0,-1};request.hitDistance=10;request.baseDamage=34;
        runner.Expect(!damage.Apply(runtime,nullptr,request).damageApplied,"primary fire cannot accidentally open the lock-only clamp");
        escape.ObserveRelease(escape.Target());
        runner.Expect(escape.Aiming() && !escape.Arc().enabled,"release alone never starts a jump or claims a clear");
        request.shotId=2;request.lockOnContact=true;const auto hit=damage.Apply(runtime,nullptr,request);
        runner.Expect(hit.destroyed && escape.AcceptLockHit(hit.targetActorId,hit.destroyed),"a real confirmed lock impact opens the route");
        runner.Expect(escape.TimeScale()==.55f,"clamp impact starts from the current time scale");
        auto beforeLaunch=escape.View();
        while(escape.Current()==RailBridgeEscape::Phase::kRelease) {
            beforeLaunch=escape.View();
            escape.Tick(dt,1050,runtime);
        }
        const auto launchView=escape.View();
        runner.Expect(std::abs(launchView.fovY-beforeLaunch.fovY)<.001f &&
            std::abs(launchView.positionOffset.y-beforeLaunch.positionOffset.y)<.001f && escape.TimeScale()==1,
            "ramp deployment hands off to the launch without a camera cut or time scale step");
        runner.Expect(escape.LaunchPresentation().IgnitionPulse()==1 && escape.RequestedSpeed()<20,
            "ignition starts at ramp handoff as the requested speed begins to ramp");
        float furthestTurn=0;
        for(std::int32_t i=0;i<fps;++i) {
            escape.Tick(dt,1050,runtime);
            furthestTurn=(std::max)(furthestTurn,escape.LaunchPresentation().SpinDegrees());
        }
        runner.Expect(furthestTurn>=359 && !escape.LaunchPresentation().Spinning(),
            "the shared boost spin completes a single turn before the cart leaves the ramp");
        runner.Expect(std::abs(RailBridgeStructure::RampHeight(escape,1)-escape.Arc().rise)<.001f,"releasing the real pin lifts the sagging deck into the authoritative launch curve");
        runner.Expect(escape.Arc().enabled && escape.RequestedSpeed()>68 && !escape.Complete(),"the opened ramp enables actual acceleration without an early clear");
        auto combinedStep = escape;
        combinedStep.Tick(dt, combinedStep.Arc().Landing()+1, runtime);
        runner.Expect(combinedStep.Current()==RailBridgeEscape::Phase::kLanding &&
            combinedStep.PhaseAge()==0 && combinedStep.TakeLanding() && !combinedStep.TakeLanding(),
            "a distance step crossing both markers enters Landing once in the same tick");
        escape.Tick(dt,escape.Arc().Launch()+1,runtime);
        runner.Expect(escape.Current()==RailBridgeEscape::Phase::kFlight && !escape.Complete(),"takeoff waits for real traveled distance");
        escape.Tick(dt,escape.Arc().Landing()+1,runtime);
        for(std::int32_t i=0;i<fps*2;++i)escape.Tick(dt,escape.Arc().Landing()+1,runtime);
        runner.Expect(escape.Complete(),"only landing and settling confirm the escape");
        auto missed=frozen;for(std::int32_t i=0;i<fps*6;++i)missed.Tick(dt,1050,runtime);
        runner.Expect(missed.TakeRetry() && !missed.Complete(),"missed release requests a short checkpoint retry");
        missed=frozen;missed.ObserveRelease(missed.Target());for(std::int32_t i=0;i<fps*5;++i)missed.Tick(dt,1050,runtime);
        runner.Expect(missed.TakeRetry(),"a failed laser flight cannot stall the cinematic forever");
    }
    RailPath rail;rail.SetControlPoints({{{0,0,0},18,32},{{0,0,1000},18,32}});
    CourseAsset course;CourseRuntime runtime;runtime.Bind(&course);
    RailVehicleMovementSystem vehicle;vehicle.Initialize(RailVehicleDefinition::MineCartDefaults());
    RailVehicleRideArc arc;arc.enabled=true;arc.start=100;
    RailVehicleTrackContactPoseSolver solver;
    for(float d:{110.0f,145.0f,180.0f,230.0f,245.0f}) {
        vehicle.Reset(d,60,&rail);runtime.Reset(d);RailVehicleMovementInput input;
        input.deltaTime=1.0f/60;input.requestedSpeed=60;input.railPath=&rail;input.courseRuntime=&runtime;input.rideArc=&arc;
        const auto& state=vehicle.Update(input).state;
        runner.Expect(std::abs(state.position.y-1.4f-arc.Height(state.distance))<.001f,"authoritative vehicle and weapon mounts follow the same jump path");
        RailVehicleTrackContactPoseInput contact;contact.definition=&vehicle.Definition();contact.state=&state;contact.railPath=&rail;contact.rideArc=&arc;
        const auto& frame=solver.Solve(contact);
        runner.Expect(frame.valid && frame.allWheelsSupported!=arc.Airborne(state.distance),"contact solver preserves lifted wheel geometry and reports unsupported flight");
    }
    for(const char* name:{"BridgeEscapeRamp.obj","BridgeEscapeClamp.obj","BridgeEscapeDebris.obj","BridgeEscapeSpan.obj","BridgeEscapeLeaf.obj","BridgeEscapeLink.obj","BridgeEscapePylon.obj","BridgeEscapeTornJoint.obj"}) {
        const auto mesh=LoadModelWithAssimp("Resources/enemies/ElitePursuers",name);
        runner.Expect(!mesh.indices.empty() && ValidateModelGeometryOrientation(mesh) && AuditModelClosedSurface(mesh).IsValid(),std::string("escape mesh imports closed and consistently wound: ")+name);
    }
    for(std::int32_t fps:{30,60,120})for(float entry:{0.0f,36.0f,78.0f}) {
        RailBridgeEscape escape;CourseSpawnRuntime actors;escape.Begin(400,{},350,entry);
        auto definition=RailVehicleDefinition::MineCartDefaults();definition.maximumSpeed=100;
        RailVehicleMovementSystem cart;cart.Initialize(definition);cart.Reset(400,entry,&rail);runtime.Reset(400);
        float highest=0;bool safe=true,reachable=true,hit=false;
        for(std::int32_t i=0;i<fps*18 && !escape.Complete();++i) {
            RailVehicleMovementInput input;input.deltaTime=escape.TimeScale()/fps;input.requestedSpeed=escape.RequestedSpeed();
            input.manualBoostMultiplier=2;input.motionEnvelopeActive=true;input.accelerationLimit=50;input.brakingLimit=42;input.jerkLimit=240;
            input.courseRuntime=&runtime;input.railPath=&rail;input.rideArc=&escape.Arc();
            const auto& frame=cart.Update(input);escape.Tick(1.0f/fps,frame.state.distance,actors);
            if(!escape.Arc().enabled)safe&=frame.state.distance<escape.Arc().start;
            if(escape.Aiming() && escape.PhaseAge()<.05f)reachable&=escape.TargetRail().z-frame.state.distance+22<=120;
            if(escape.Aiming() && escape.PhaseAge()>=4.8f && !hit) {hit=true;escape.AcceptLockHit(escape.Target(),true);}
            highest=(std::max)(highest,escape.Arc().Height(frame.state.distance));
        }
        runner.Expect(safe && reachable && highest>14 && escape.Complete(),"braked, normal and boosted entries reserve stopping room, keep the pin in lock range, and complete a late-input jump at every frame rate");
    }
}

void TestPostBossTiming(RegressionRunner& runner) {
    for(std::int32_t fps:{30,60,120})for(float speed:{21.87f,36.45f,43.74f,51.03f})for(float clear:{3500.0f,6200.0f}) {
        RailPostBossSequence sequence;CourseSpawnRuntime runtime;CourseEventDispatcher dispatcher;
        float d=clear;
        for(std::int32_t i=0;i<fps*4;++i){sequence.Update(1.0f/fps,d,false,runtime,dispatcher);d+=speed/fps;}
        runner.Expect(!sequence.Started() && runtime.Enemies().empty(),"a living miniboss never starts the bridge or rear pair");
        sequence.Update(1.0f/fps,d,true,runtime,dispatcher);const float anchor=sequence.Anchor();
        runner.Expect(std::abs(sequence.Scenery().front().distance-anchor-RailPostBossSequence::kBridgeStart)<.01f,"the bridge is placed relative to the actual early/late clear");
        const auto floor=sequence.TerrainPreview(TerrainEditLayer{}).Evaluate(anchor+600,4.712389f).radialOffset;
        runner.Expect(floor>8 && floor<32 && sequence.TerrainPreview(TerrainEditLayer{}).Evaluate(anchor+600,0).radialOffset>16,
            "the derived valley opens laterally with a bounded gentle floor, without editing the source course");
        const auto frozen=sequence;sequence.Update(0,d+1000,true,runtime,dispatcher);
        runner.Expect(sequence.Age()==frozen.Age() && sequence.ActorIds()==frozen.ActorIds(),"pause advances neither the sequence nor its actors");
        bool notice=false;for(std::int32_t i=0;i<fps*25;++i) {
            d+=speed/fps;sequence.Update(1.0f/fps,d,true,runtime,dispatcher);
            if(sequence.CurrentPhase()==RailPostBossSequence::Phase::kNotice && !notice) {
                notice=true;
                runner.Expect(sequence.Age()>=RailPostBossSequence::kMinimumBreather &&
                    d-anchor>=RailPostBossSequence::kBridgeStart && sequence.CheckpointPending(),
                    "the rear checkpoint is captured on the bridge ahead of the camera turn");
            }
            if(sequence.CurrentPhase()==RailPostBossSequence::Phase::kCombat)break;
        }
        runner.Expect(notice && runtime.Enemies().size()==2 && sequence.CameraWeight()==1,"exactly two real pursuers enter after the vista, bridge and camera turn");
        runner.Expect(sequence.Age()>=7 && sequence.Age()<=9,"brake, cruise and boost reach rear combat in seven to nine seconds");
        runner.Expect(!sequence.Complete(),"merely travelling through the new section never claims a combat clear");
        const auto checkpoint=sequence;const auto ids=sequence.ActorIds();
        sequence.Update(1,d+speed,true,runtime,dispatcher);sequence=checkpoint;
        sequence.Update(1.0f/fps,d,true,runtime,dispatcher);
        runner.Expect(sequence.ActorIds()==ids && runtime.Enemies().size()==2 && sequence.Anchor()==anchor,"restoring sequence history preserves the bridge origin and never respawns its pair");
        const float fangHull=runtime.Enemies()[0].desc.hitPoints;
        runner.Expect(fangHull==2534.4f && runtime.Enemies()[1].desc.hitPoints==1900.8f,
            "both pursuers spawn with their authored endurance hulls");
        const float dt=1.0f/fps;
        // Old clear thresholds must still be in combat. A timed exit must
        // leave enough physical bridge for the authored escape jump.
        const auto setFangHull=[&](float hp) {
            auto damaged=runtime.CaptureCheckpoint();
            auto& fang=damaged.enemies.front();
            fang.desc.hitPoints=fang.combatState.currentHitPoints=hp;
            runner.Expect(runtime.RestoreCheckpoint(damaged),"restore the timing fixture with specified hull damage");
        };
        setFangHull(fangHull*.75f);
        while(sequence.SurvivalSeconds()<27 && !sequence.EscapeActive()) {
            d+=speed*dt;sequence.Update(dt,d,true,runtime,dispatcher);
        }
        runner.Expect(!sequence.EscapeActive() && sequence.HullSmoke(0).Stage()==1 &&
            sequence.HullSmoke(1).Stage()==0,"25 percent hull damage opens one vent on the struck pursuer only");
        const float firstVent=sequence.HullSmoke(0).since.front();
        setFangHull(fangHull*.25f);
        sequence.Update(dt,d,true,runtime,dispatcher);
        runner.Expect(!sequence.EscapeActive() && sequence.HullSmoke(0).Stage()==3 &&
            sequence.HullSmoke(0).since.front()==firstVent,
            "deeper damage opens the darker vents and keeps the original trail clock");
        for(std::int32_t i=0;i<fps*40 && !sequence.EscapeActive();++i) {
            d+=speed*dt;sequence.Update(dt,d,true,runtime,dispatcher);
        }
        runner.Expect(sequence.EscapeActive() && sequence.SurvivalSeconds()>=RailPostBossSequence::kSurvivalGoalSeconds &&
            sequence.SurvivalSeconds()<RailPostBossSequence::kSurvivalGoalSeconds+dt+.01f &&
            sequence.Escape().Arc().Landing()<anchor+RailPostBossSequence::kBridgeStart+RailPostBossSequence::kBridgeLength,
            "the longer survival clock still leaves bridge runway for the jump");
    }
}

void TestRearWarningPreview(RegressionRunner& runner) {
    using Phase = RailPostBossSequence::Phase;
    CourseAsset course;
    std::string error;
    runner.Expect(course.LoadFromFile(kRailShortCoursePath, &error), "rear preview loads the full production course");
    const auto cooked = CourseWaveRuntimeCompiler{}.Compile(course, {});
    runner.Expect(cooked.succeeded, "rear preview compiles the production waves");
    CourseSpawnRuntime runtime;
    CourseGameplayWaveRuntimeBridge waves;
    runner.Expect(waves.Bind(&cooked.program, &runtime, 0.0f, &error), "rear preview binds the production waves");
    float distance = ShortRunFinishDistance(cooked.program.railLength);
    waves.Reset(distance, true);
    runner.Expect(waves.Phase(RailPostBossSequence::kMinibossWaveId) == CourseGameplayWavePhase::kCompleted &&
        waves.Stats().completedWaves == cooked.program.waves.size() && runtime.Enemies().empty(),
        "skipping earlier waves includes the carrier and spawns no earlier enemies");
    runner.Expect(waves.RestoreCheckpoint(waves.CaptureCheckpoint(), &error) && runtime.Enemies().empty(),
        "restoring a preview checkpoint does not resurrect the skipped waves");

    RailPostBossSequence sequence;
    CourseEventDispatcher dispatcher;
    sequence.StartBeforeWarning(distance, &course.terrainEditLayer);
    runner.Expect(sequence.CurrentPhase() == Phase::kAftermath && !sequence.Scenery().empty() && sequence.CameraWeight() == 0,
        "preview starts before the warning with the forward camera and normal bridge scenery");
    bool sawWarning = false;
    bool sawTurn = false;
    for (std::int32_t frame = 0; frame < 60 * 12 && sequence.CurrentPhase() != Phase::kCombat; ++frame) {
        distance += 27.0f / 60.0f;
        sequence.Update(1.0f / 60.0f, distance, false, runtime, dispatcher);
        if (frame == 44) runner.Expect(sequence.CurrentPhase() == Phase::kAftermath, "the warning has a short lead-in");
        if (frame == 62) runner.Expect(sequence.CurrentPhase() == Phase::kVista, "the warning starts after about one second");
        sawWarning = sawWarning || sequence.CurrentPhase() == Phase::kNotice;
        sawTurn = sawTurn || (sequence.CurrentPhase() == Phase::kTurning && sequence.CameraWeight() > 0);
    }
    runner.Expect(sawWarning && sawTurn && sequence.CameraWeight() == 1 && runtime.Enemies().size() == 2,
        "the normal warning and camera turn lead to both live pursuers without fighting the carrier");
}

void TestVeilModularModel(RegressionRunner& runner) {
    size_t triangles=0;
    for(const auto& part:RailVeilModel::kParts) {
        const auto model=LoadModelWithAssimp(RailVeilModel::kDirectory,part.file);
        runner.Expect(!model.vertices.empty() && model.indices.size()>0 && ValidateModelGeometryOrientation(model),
            std::string("Veil rigid part imports with consistent normals: ")+part.id);
        runner.Expect(AuditModelClosedSurface(model).IsValid(),std::string("Veil rigid part has a closed surface: ")+part.id);
        triangles+=model.indices.size()/3;
    }
    runner.Expect(triangles<12000,"the complete ten-part Veil remains within a modest gameplay mesh budget");
    for(size_t index:{size_t{4},size_t{5}}) {
        const auto model=LoadModelWithAssimp(RailVeilModel::kDirectory,RailVeilModel::kParts[index].file);
        RailVeilAttackFrame deployed;deployed.opening=1;
        const auto closed=RailVeilModel::EvaluatePart(index,{},false,false).local;
        const auto open=RailVeilModel::EvaluatePart(index,deployed,false,false).local;
        float closedFront=100,openFront=100;
        for(const auto& vertex:model.vertices) {
            const auto& p=vertex.position;
            const auto depth=[&](const auto& m){return p.x*m.m[0][2]+p.y*m.m[1][2]+p.z*m.m[2][2]+m.m[3][2];};
            closedFront=(std::min)(closedFront,depth(closed));openFront=(std::min)(openFront,depth(open));
        }
        runner.Expect(closedFront<RailVeilModel::kMuzzle.z-.04f && openFront>RailVeilModel::kMuzzle.z+.15f,
            "closed jaw protects the nose; deployed armour retracts behind the beam's real muzzle");
    }
    const auto panel=LoadModelWithAssimp(RailVeilModel::kDirectory,"VeilBoostPanel.obj");
    runner.Expect(!panel.indices.empty() && ValidateModelGeometryOrientation(panel) && AuditModelClosedSurface(panel).IsValid(),
        "Veil's breakable panel keeps a closed readable badge in the fighter's own material palette");
    const auto sensorPart=RailVeilModel::kParts[6].pivot;
    TwinShieldDronePose pose;pose.position={7,12,-25};pose.rotation={.2f,.7f,-.1f};pose.flightBank=.65f;pose.scale={3,3,3};
    const auto sensorWorld=RearSubsystemWorldCenter(pose,sensorPart);
    const auto hitWorld=VeilSensorWorldCenter(pose);
    runner.Expect(std::abs(sensorWorld.x-hitWorld.x)+std::abs(sensorWorld.y-hitWorld.y)+std::abs(sensorWorld.z-hitWorld.z)<.001f,
        "sensor geometry uses the actual banked gameplay hit anchor");
    RailVeilModelPresentation lastShot;
    pose.visible=true;
    const ge3::Vector3 storedMuzzle{-22,12,990};
    lastShot.UpdateBridge(pose,{0,0,1160},RailBridgeEscape::kFireSeconds,RailBridgeEscape::kFireSeconds,&storedMuzzle);
    const auto& wreck=lastShot.Frame();
    const auto wreckMuzzle=RailVeilModel::MuzzleWorld(wreck.bridgePose,wreck);
    runner.Expect(wreck.bridgeWreck && std::abs(wreckMuzzle.x-storedMuzzle.x)+std::abs(wreckMuzzle.y-storedMuzzle.y)+
        std::abs(wreckMuzzle.z-storedMuzzle.z)<.001f,"the wreck reaches the stored muzzle at the first instant of fire");
    for(std::int32_t fps:{30,60,120}) {
        RailVeilModelPresentation visual;const float dt=1.0f/fps;
        for(std::int32_t i=0;i<fps;++i)visual.Update(dt,true,false,1.8f-float(i)*dt);
        runner.Expect(visual.Frame().opening==1 && visual.Frame().charge>0,"the beam clock opens the armour and charges the optical core");
        const auto before=visual.Frame();visual.Update(0,false,true,0);
        runner.Expect(visual.Frame().opening==before.opening && visual.Frame().charge==before.charge,"pause freezes the model's charging pose");
        const auto top=RailVeilModel::EvaluatePart(4,visual.Frame(),true,false);
        const auto bottom=RailVeilModel::EvaluatePart(5,visual.Frame(),true,false);
        runner.Expect(top.local.m[1][2]*bottom.local.m[1][2]<0,"armour petals rotate in opposite directions around separate hinges");
        runner.Expect(std::abs(RailVeilModel::EvaluatePart(7,visual.Frame(),false,false).local.m[1][2])<.001f,
            "the sensor cover stays closed outside its real damage window even while the main gun charges");
        visual.Update(dt,true,true,0);visual.Update(dt,true,true,0);
        runner.Expect(visual.Frame().recoil>.02f,"the real fire edge recoils the main cannon");
        const auto cannon=RailVeilModel::EvaluatePart(3,visual.Frame(),false,false);
        const auto parent=BuildTwinShieldDroneWorldMatrix(pose);
        const auto cannonWorld=ge3::Multiply(cannon.local,parent);
        const ge3::Vector3 lipLocal{0,0,-.92f}; // muzzle - cannon pivot
        ge3::Vector3 lip{};for(std::int32_t i=0;i<3;++i) {
            const float value=lipLocal.x*cannonWorld.m[0][i]+lipLocal.y*cannonWorld.m[1][i]+lipLocal.z*cannonWorld.m[2][i]+cannonWorld.m[3][i];
            if(i==0)lip.x=value;else if(i==1)lip.y=value;else lip.z=value;
        }
        const auto muzzle=RailVeilModel::MuzzleWorld(pose,visual.Frame());
        runner.Expect(std::abs(lip.x-muzzle.x)+std::abs(lip.y-muzzle.y)+std::abs(lip.z-muzzle.z)<.001f,
            "beam origin follows the actual moving gun lip under bank, heading and scale");
        runner.Expect(!RailVeilModel::EvaluatePart(6,visual.Frame(),true,true).visible &&
            !RailVeilModel::EvaluatePart(7,visual.Frame(),true,true).visible,"broken sensor removes only the independent lens and its cover");
        for(std::int32_t i=0;i<fps;++i)visual.Update(dt,false,false,0);
        runner.Expect(visual.Frame().opening==0 && visual.Frame().recoil<.001f,"interruption or recovery closes the shroud and settles recoil without another fire event");
    }
}

void TestVeilSensorAim(RegressionRunner& runner) {
    for(const std::int32_t mode:{0,1,2}) {
        const bool damaged=mode!=0;
        CourseSpawnRuntime runtime;
        CourseEnemyActorDesc desc;
        desc.actorAssetId="rear_veil";
        desc.spawnDistance=80;
        desc.bulletCount=1;
        desc.behaviorDefinition=EnemyBehaviorDefinition::Commercial(EnemyBehaviorArchetype::kAssault);
        std::string error;
        runner.Expect(desc.projectileDefinition.LoadFromFile(
            "Resources/courses/projectiles/enemy_rear_pursuit.projectile",&error),
            "Veil sensor test loads the live rear projectile");
        desc.projectileDefinitionId=desc.projectileDefinition.id;
        if(!runtime.SpawnEnemyActor(desc,&error)) {
            runner.Expect(false,"Veil sensor test spawns the live actor");
            continue;
        }

        auto ready=runtime.Enemies().front();
        EnemyCombatSystem::AdvancePoseForPrediction(ready,ready.combatDefinition.spawnDurationSeconds+.01f);
        RestoreEnemyFixture(runner,runtime,ready);
        const uint32_t id=runtime.Enemies().front().actorId;
        runtime.SetRearPursuerFormation(id,32,-9,8,0,true);
        EnemyTargetingSystem targeting;
        EnemyTargetingFrameInput input;
        input.deltaTime=1.0f/60;
        input.playerDistance=110;
        input.playerLateralOffset=-2;
        input.playerVerticalOffset=4;
        targeting.Update(runtime,input);
        if(damaged) {
            CourseCollisionSystem collision;
            for(uint64_t shot=1;shot<=2;++shot) {
                WeaponHitRequest hit;
                hit.shotId=shot;
                hit.hitKind=RailAimHitKind::kEnemy;
                hit.targetActorId=id;
                hit.sourceIndex=kVeilSensorHitSource;
                hit.hitNormal={0,0,-1};
                hit.damageType=WeaponDamageType::kEnergy;
                hit.baseDamage=12;
                hit.lockOnContact=mode==2;
                const auto result=collision.ApplyWeaponHit(runtime,nullptr,hit);
                runner.Expect(result.damageApplied && result.weakPointHit,
                    "an aimed primary or lock contact removes exposed sensor HP, reject="+
                    std::to_string(std::int32_t(result.rejectReason)));
            }
        }

        runtime.SetRearPursuerFormation(id,32,-9,8,0);
        auto actor=runtime.Enemies().front();
        runner.Expect(actor.veilSensorHitPoints==(damaged?0:kVeilSensorHitPoints) &&
            actor.desc.hitPoints==desc.hitPoints,"sensor damage leaves Veil's hull intact");
        actor.attackState.tokenReserved=true;
        actor.attackState.intentSequence=17;
        actor.attackState.tokenId=41;
        RestoreEnemyFixture(runner,runtime,actor);
        input.playerLateralOffset=3;
        targeting.Update(runtime,input);
        const auto launch=ResolveEnemyProjectileScheduledLaunch(runtime.Enemies().front(),0,0);
        runner.Expect(launch.projectile.active &&
            std::abs(launch.projectile.lockedTargetLateralOffset-(damaged?-2.0f:3.0f))<.001f,
            "Veil's live round tracks the later lane with an intact sensor and the descent lane with a damaged sensor");
    }
}

void TestFangArmourImpact(RegressionRunner& runner) {
    CourseAsset course;
    course.railPoints = {{{0,24,0},70,36.45f},{{0,24,200},70,36.45f}};
    RailPath rail;
    course.ApplyToRailPath(rail);
    const auto vehicle = RailVehicleDefinition::MineCartDefaults();
    RailVehicleRuntimeState state;
    state.initialized = true;
    state.previousDistance = 100.0f;
    state.distance = 105.0f;
    RailVehicleBodyCollisionInput body;
    body.vehicleDefinition = &vehicle;
    body.vehicleState = &state;
    body.railPath = &rail;

    CourseSpawnRuntime runtime;
    auto spawn = [&](uint64_t id, const char* definition, float lateral, float travel) {
        CourseBulletActor round;
        round.initialized = true;
        round.projectileId = id;
        round.definitionId = definition;
        round.spawnDistance = 91.0f;
        round.distanceOffset = travel;
        round.previousLateralOffset = round.lateralOffset = lateral;
        round.previousVerticalOffset = round.verticalOffset = vehicle.bodyVerticalOffset;
        round.radius = 0.45f;
        round.damage = 6.0f;
        runner.Expect(runtime.SpawnProjectile(round), "Fang impact fixture spawns each round");
    };
    for (uint64_t id : {1, 2, 3}) spawn(id, "enemy_fang_chase", 1.9f, 10.0f);
    spawn(4, "enemy_fang_chase", 0.0f, 4.0f); // The cart pulls away.
    spawn(5, "enemy_rear_pursuit", 1.9f, 10.0f);

    CourseCollisionSystem collision;
    CourseCollisionFrameInput input;
    input.railPath = &rail;
    input.player.distance = state.distance;
    input.player.verticalOffset = vehicle.bodyVerticalOffset;
    input.vehicleBody = &body;
    const auto stats = collision.Update(runtime, input);
    runner.Expect(stats.enemyBulletHits == 1 && stats.playerHitsRejected == 2 &&
        std::abs(stats.playerDamage - 6.0f) < .01f,
        "three Fang armour strikes still deal damage only once during invulnerability");

    EnemyProjectilePresentationInput presentationInput;
    presentationInput.runtime = &runtime;
    presentationInput.railPath = &rail;
    presentationInput.projectileContacts = collision.ProjectileContacts();
    presentationInput.playerDamageResults = collision.PlayerDamageResults();
    EnemyProjectilePresentationBridge presentation;
    presentation.Update(presentationInput);
    const auto& frame = presentation.Frame();
    const float fraction = (9.0f - vehicle.collisionHalfExtents.z - 0.45f) / 5.0f;
    const auto hull = rail.Evaluate(std::lerp(state.previousDistance, state.distance, fraction));
    const ge3::Vector3 rearPlate = {
        hull.position.x + 1.9f, hull.position.y + vehicle.bodyVerticalOffset,
        hull.position.z - vehicle.collisionHalfExtents.z};
    std::uint32_t impacts = 0;
    for (const auto& event : frame.events) {
        if (event.kind != EnemyProjectilePresentationEventKind::kImpacted) continue;
        ++impacts;
        runner.Expect(event.projectileId >= 1 && event.projectileId <= 3 &&
            !event.surfaceImpact && event.impactNormal.z < -.99f &&
            std::abs(event.worldPosition.x - rearPlate.x) < .01f &&
            std::abs(event.worldPosition.y - rearPlate.y) < .01f &&
            std::abs(event.worldPosition.z - rearPlate.z) < .01f,
            "the burst is on the moving rear armour face, including invulnerable impacts");
    }
    runner.Expect(impacts == 3 && frame.projectiles.size() == 2 &&
        std::all_of(frame.projectiles.begin(), frame.projectiles.end(),
            [](const auto& projectile) { return projectile.projectileId == 4 || projectile.projectileId == 5; }),
        "the impact frame shows one explosion per stopped Fang round, while the outrun and Veil rounds survive");
}

void TestRearPursuitCombat(RegressionRunner& runner) {
    TestFangArmourImpact(runner);
    TestVeilSensorAim(runner);
    {
        RailVeilLightning::Chain aim;
        aim.Begin(100.0f, RailVeilLightning::kCruiseSpeed);
        const auto initial = aim.Bounds(2);
        aim.Advance(.20f, 110.0f, 50.0f);
        runner.Expect(!aim.Locked() && aim.ShowsFootprint(2) && aim.Bounds(2).nearDistance > initial.nearDistance + 5.0f,
            "the displayed lightning band tracks the changed speed before commit");
        aim.Advance(.30f, 125.0f, 50.0f);
        const auto committed = aim.positions;
        const auto band = aim.Bounds(2);
        runner.Expect(aim.Locked() && std::abs(band.farDistance-band.nearDistance-2*RailVeilLightning::kHalfDepth)<.001f,
            "the committed band exposes the exact longitudinal damage width");
        auto warning = aim;
        warning.Advance(RailVeilLightning::kFirstStrikeSeconds - .01f - warning.age, band.nearDistance, 0.0f);
        runner.Expect(warning.Locked() && warning.BeforeFirstStrike() && warning.ShowsFootprint(2) &&
            warning.positions == committed && warning.hits == 0,
            "the fixed red bands remain visible without striking during the extended reaction window");
        for (const float position : {band.nearDistance - .02f, band.nearDistance, band.farDistance, band.farDistance + .02f}) {
            auto strike = aim;
            strike.Advance(.25f, position, 74.0f);
            strike.Advance(RailVeilLightning::kStrikeTimes.back()+.12f-strike.age, position, 0.0f);
            runner.Expect(strike.positions == committed &&
                ((strike.hitNow & 4u) != 0) == band.Intersects(position,position),
                "standing inside either marked edge takes the strike, and standing just outside avoids it");
            strike.Advance(RailVeilLightning::kClearance+.02f-strike.age, position, 0.0f);
            runner.Expect(!strike.ShowsFootprint(2) && !strike.hitNow,"the third band clears when the core expires");
        }
    }
    for(std::int32_t fps:{20,30,60,120}) for(float brakeDelay:{-1.0f,
        RailVeilLightning::kFirstStrikeSeconds-.13f, RailVeilLightning::kFirstStrikeSeconds-.08f}) {
        const bool brake=brakeDelay>=0;
        const float dt=1.0f/fps;
        RailVeilLightning::Chain chain;
        chain.Begin(100.0f,RailVeilLightning::kCruiseSpeed);
        const auto initialPositions=chain.positions;
        auto lockedPositions=initialPositions;
        bool wasLocked=false;
        float lockedAt=0.0f;
        RailManualBrake input;
        float distance=100;
        uint8_t order=0;
        for(std::int32_t frame=0;frame*dt<RailVeilLightning::kClearance+.25f;++frame) {
            input.SetInput(brake && frame*dt>=brakeDelay-.0001f,true);input.Update(dt);
            const float speed=RailVeilLightning::kCruiseSpeed*std::lerp(1.0f,RailManualBrake::kMinimumMultiplier,input.Blend());
            distance+=dt*speed;
            chain.Advance(dt,distance,speed);
            if(chain.Locked() && !wasLocked) {
                lockedPositions=chain.positions;
                lockedAt=chain.age;
            }
            wasLocked=chain.Locked();
            if(chain.flashNow) {
                runner.Expect(chain.flashNow==(1u<<order),"Veil rail lightning strikes far to near");
                if(order==0)runner.Expect(chain.age-lockedAt>=.82f-dt-.001f,
                    "the first lightning column leaves at least .82 seconds after the lock, within one update");
                ++order;
            }
        }
        runner.Expect(order==3 && chain.positions==lockedPositions &&
            std::abs(lockedPositions.back()-initialPositions.back())<.01f && chain.hits==(brake?0u:4u) &&
            chain.CounterOpen()==brake,"cruise hits the nearest column, while late braking clears all three");
    }
    for(std::int32_t fps:{30,60,120}) {
        using Phase=RailPursuerCoordination::CrossfirePhase;
        RailPursuerCoordination planner;
        RailPursuerCoordination::Input input;
        input.aircraft[0].alive=input.aircraft[0].ready=true;
        input.aircraft[0].gap=32;input.aircraft[0].lateral=6;input.aircraft[0].height=6;
        input.fangNearPanel=2;input.playerLane=.17f;input.playerHeight=3;
        const float dt=1.0f/fps;
        for(std::int32_t i=0;i<fps*3 && !planner.FangCanFire();++i)planner.Tick(dt,input);
        runner.Expect(planner.FangCanFire(),"Fang opens with its ordinary burst");
        input.aircraft[0].shots=1;
        for(std::int32_t i=0;i<fps*7 && planner.FangCrossfire().phase!=Phase::kWarning;++i)planner.Tick(dt,input);
        runner.Expect(planner.FangCrossfire().phase==Phase::kWarning && !planner.FangCanFire(),
            "the second Fang reservation begins a dedicated crossfire warning");
        input.fangNearPanel=-1;
        input.playerLane=-.83f;
        input.aircraft[0].lineClear=input.aircraft[0].readable=false;
        for(std::int32_t i=0;i<fps && !planner.CrossfireRoundDue();++i)planner.Tick(dt,input);
        const auto& attack=planner.FangCrossfire();
        runner.Expect(planner.CrossfireRoundDue() && attack.age>=.80f && attack.age<=.80f+dt+.001f && attack.lane==.17f &&
            planner.AircraftState(0).formation.y<0 && std::abs(planner.AircraftState(0).bank)>.85f,
            "Fang keeps the reserved warning as its view is blocked and its selected wing panel is lost");
        auto persistentlyBlocked=planner;
        for(std::int32_t i=0;i<fps/2 && persistentlyBlocked.CrossfireRoundDue();++i) {
            persistentlyBlocked.DeferCrossfireRound(dt);
            persistentlyBlocked.Tick(dt,input);
        }
        runner.Expect(!persistentlyBlocked.AircraftState(0).reserved &&
            persistentlyBlocked.FangCrossfire().phase==Phase::kIdle,
            "Fang cancels when the shot stays blocked beyond the launch wait");
        for(std::int32_t i=0;i<fps/6 && planner.CrossfireRoundDue();++i) {
            planner.DeferCrossfireRound(dt);
            planner.Tick(dt,input);
        }
        runner.Expect(planner.CrossfireRoundDue() && attack.phase==Phase::kWarning && attack.rounds==0,
            "Fang holds its first round during a brief obstruction at launch");
        input.aircraft[0].lineClear=input.aircraft[0].readable=true;
        planner.CrossfireRoundEmitted(3);
        for(std::int32_t i=0;i<2;++i) {
            for(std::int32_t frame=0;frame<fps && !planner.CrossfireRoundDue();++frame)planner.Tick(dt,input);
            runner.Expect(planner.CrossfireRoundDue(),"Fang keeps the remaining shot intervals after its launch wait");
            planner.CrossfireRoundEmitted(3);
        }
        runner.Expect(planner.FangCrossfire().rounds==3 && !planner.CrossfireRoundDue(),
            "Fang completes all three crossfire rounds after losing the selected wing panel");
        for(std::int32_t frame=0;frame<fps*6 && !planner.FangCrossfire().aimVolley;++frame)planner.Tick(dt,input);
        runner.Expect(planner.FangCrossfire().aimVolley && planner.FangCrossfire().phase==Phase::kWarning &&
            !planner.CrossfireRoundDue(),
            "Fang warns before the alternating volleys");
        for(std::int32_t frame=0;frame<fps*2 && !planner.CrossfireRoundDue();++frame)planner.Tick(dt,input);
        const float warning=RailPursuerCoordination::kAimVolleyWarningSeconds;
        runner.Expect(planner.CrossfireRoundDue() && planner.FangCrossfire().age>=warning &&
            planner.FangCrossfire().age<=warning+dt+.001f,"Fang's turning volley gives a full warning");
        std::array<ge3::Vector3,RailPursuerCoordination::kAimSalvoCount> formations{};
        constexpr auto kCount=RailPursuerCoordination::kAimVolleyRoundCount;
        for(std::uint32_t round=0;round<kCount;++round) {
            if(round>0) {
                const float release=RailPursuerCoordination::AimRoundTime(round);
                runner.Expect(!planner.CrossfireRoundDue() && planner.FangCrossfire().AimVolleyPreparing(),
                    "the next round is delayed while Fang keeps turning");
                for(std::int32_t frame=0;frame<fps && !planner.CrossfireRoundDue();++frame)planner.Tick(dt,input);
                runner.Expect(planner.CrossfireRoundDue() && planner.FangCrossfire().age>=release &&
                    planner.FangCrossfire().age<=release+dt+.001f,"the rounds retain their authored spacing");
            }
            if(round%RailPursuerCoordination::kAimSalvoRounds==0)
                formations[round/RailPursuerCoordination::kAimSalvoRounds]=planner.AircraftState(0).formation;
            planner.CrossfireRoundEmitted(kCount);
        }
        runner.Expect(!planner.CrossfireRoundDue() && !planner.FangCrossfire().AimVolleyPreparing(),
            "the turning volley fires exactly six rounds");
        runner.Expect(formations[0].y>7 && std::abs(formations[1].y)<3 && formations[2].y<-7 &&
            formations[1].z>9 && formations[1].z>formations[0].z && formations[1].z>formations[2].z &&
            std::abs(planner.AircraftState(0).bank)>.75f,"Fang banks through a continuous left, high and right pass");

        for(size_t salvo=0;salvo<kFangAimVolleyRoles.size();++salvo) {
            CourseBulletActor arcing;
            arcing.definitionId=kFangAimVolleyRound;
            arcing.sourceRole=kFangAimVolleyRoles[salvo];
            arcing.forwardSpeed=60;
            arcing.lockedTargetDistance=60;
            for(std::int32_t frame=0;frame<fps/2;++frame)AdvanceEnemyProjectileTrajectory(arcing,dt);
            const auto extent=kFangAimVolleyExtents[salvo];
            runner.Expect(std::abs(arcing.lateralOffset-extent.x)<.01f &&
                std::abs(arcing.verticalOffset-extent.y)<.01f,"each salvo has a distinct lane and height");
            for(std::int32_t frame=0;frame<fps/2+1;++frame)AdvanceEnemyProjectileTrajectory(arcing,dt);
            runner.Expect(std::abs(arcing.lateralOffset)<.001f && std::abs(arcing.verticalOffset)<.001f,
                "all three flight paths converge on the cart after their aiming window");
        }
        CourseBulletActor round;
        round.sourceRole=kFangCrossfireRole;
        round.forwardSpeed=160;round.lateralOffset=-2.0f;round.verticalOffset=5.0f;
        round.lockedTargetDistance=12;round.lockedTargetLateralOffset=.17f;round.lockedTargetVerticalOffset=3;
        round.lateralSpeed=(.17f+2.0f)/.075f;round.verticalSpeed=-2.0f/.075f;
        for(std::int32_t i=0;i<fps/4;++i)AdvanceEnemyProjectileTrajectory(round,dt);
        runner.Expect(round.distanceOffset>35 && round.lateralOffset==.17f && round.verticalOffset==3 &&
            round.lateralSpeed==0 && round.verticalSpeed==0,"Fang rounds keep to the warned lane after entry");
    }
    for(std::int32_t fps:{30,60,120}) {
        CourseAsset course;course.railPoints={{{0,24,0},70,36.45f},{{0,24,12000},70,36.45f}};
        RailPath rail;course.ApplyToRailPath(rail);CourseSpawnRuntime runtime;CourseEventDispatcher dispatcher;
        RailPostBossSequence sequence;float distance=4000;const float dt=1.0f/fps;
        for(std::int32_t i=0;i<fps*22;++i) {
            const float speed=i<fps*18?36.45f:51.03f;distance+=speed*dt;
            sequence.Update(dt,distance,true,runtime,dispatcher);
            CourseEnemyFireSafetyFrameInput input;input.playerDistance=distance;input.playerSpeed=speed;
            input.railPath=&rail;input.hasCameraPosition=true;const auto cart=rail.Evaluate(distance).position;
            input.cameraPosition={cart.x,cart.y+7.8f,cart.z+17};
            input.cameraAllowsEnemyFire=sequence.CameraWeight()>.999f;input.deltaTime=dt;
            runtime.Update(dt,input);
        }
        runner.Expect(runtime.Enemies().size()==2,"the full runtime keeps both rear combat actors alive until defeated");
        const auto cart=rail.Evaluate(distance).position;
        const ge3::Vector3 muzzle{cart.x,cart.y+4,cart.z};
        RailTargetRegistry registry;RailTargetRegistryFrameInput query;
        query.spawnRuntime=&runtime;query.railPath=&rail;query.playerDistance=distance;
        query.cameraPosition={cart.x,cart.y+7.8f,cart.z+17};query.viewRelativeTargeting=true;query.viewForward={0,0,-1};
        registry.Build(query);
        const auto anchors=registry.Anchors();
        const auto sensors=std::count_if(anchors.begin(),anchors.end(),[](const auto& anchor){
            return anchor.target.kind==RailLockTargetKind::kVeilSensor;
        });
        runner.Expect(anchors.size()==8+size_t(sensors) && sensors<=1,
            "rear camera registers two hulls, six independent panels and at most one exposed sensor");
        for(const auto& actor:runtime.Enemies()) {
            const float rear=distance-actor.desc.spawnDistance-actor.desc.distanceOffset;
            runner.Expect(rear>=22.5f && rear<=101 && actor.combatState.canReceiveDamage && !actor.startupFlightControlled,
                "speed changes retain a damageable rear band without forward relocation or cinematic invulnerability");
        }
        CourseCollisionSystem collision;std::string error;runner.Expect(collision.LoadWeaponDefinitions("Resources/weapons",&error),"rear prototype loads production weapon definitions");
        const auto ids=sequence.ActorIds();
        const auto armorCheckpoint=runtime.CaptureCheckpoint();
        if(fps==60) {
            auto counterSequence=sequence;
            CourseSpawnRuntime counterRuntime;
            runner.Expect(counterRuntime.RestoreCheckpoint(armorCheckpoint,&error),"Fang defense binds the live pursuers");
            counterRuntime.ClearProjectiles(); // Collision prunes accepted contacts before the encounter reads them.
            std::array<EnemyProjectileShootDownResult,3> hits{};
            for(size_t i=0;i<hits.size();++i) {
                hits[i].projectileId=101+i;
                hits[i].ownerActorId=ids[0];
                hits[i].accepted=hits[i].destroyed=true;
            }
            runner.Expect(!counterSequence.OnFangIntercepts(std::span(hits).first(2),counterRuntime) &&
                !counterSequence.FangInterceptCounterOpen(),"a partially intercepted burst does not earn the counter window");
            const auto* finalIntercept=counterSequence.OnFangIntercepts(std::span(hits).last(1),counterRuntime);
            runner.Expect(finalIntercept==&hits.back() &&
                counterSequence.FangFollowupTarget()==ids[0] && counterRuntime.Enemies().front().desc.bulletCount==3,
                "the final intercepted round opens the hull counter and provides its physical contact");
            const float counterLane=counterSequence.Coordination().AircraftState(0).formation.y;
            for(std::int32_t i=0;i<5;++i)counterSequence.Update(.21f,distance,true,counterRuntime,dispatcher);
            runner.Expect(std::abs(counterSequence.Coordination().AircraftState(0).formation.y-counterLane)<.001f &&
                std::abs(counterSequence.FangInterceptCounterRemaining()-.15f)<.001f,
                "Fang holds its lane while the counter uses the remaining gameplay time");
            counterSequence.Update(.21f,distance,true,counterRuntime,dispatcher);
            runner.Expect(counterSequence.FangFollowupTarget()==0,
                "the hull counter expires within 1.25 seconds");
        }
        RailLockVolley panelVolley;
        std::vector<RailLockToken> panelTokens;
        for(const auto& anchor:registry.Anchors()) {
            if(anchor.target.kind!=RailLockTargetKind::kRearPanel || anchor.target.actorId!=ids[0]) continue;
            RailLockToken token;
            token.target=anchor.target;
            panelTokens.push_back(token);
        }
        if(panelTokens.size()==3) {
            std::array<WeaponShot,3> shots;
            for(size_t i=0;i<shots.size();++i) {
                shots[i].shotId=1000+i;
                shots[i].damageType=WeaponDamageType::kIce;
                shots[i].damage=34;
                shots[i].range=120;
            }
            CourseCollisionSystem panelCollision;
            runner.Expect(panelVolley.Enqueue(panelTokens,shots,muzzle,rail,runtime,{})==3,
                "three independent panel locks launch together");
            auto boostSequence=sequence;
            std::uint32_t breaks=0;
            for(std::int32_t i=0;i<fps*2;++i) {
                panelVolley.Update(dt,muzzle,rail,runtime,panelCollision,&course);
                if(boostSequence.OnPanelBreaks(panelVolley.Hits())) {
                    for(const auto& hit:panelVolley.Hits()) breaks+=hit.rearPanelBroken?1:0;
                    runner.Expect(boostSequence.PanelBoostMultiplier()>=1.85f,
                        "the first panel contact commands boost without the kill threshold");
                }
            }
            const auto& fang=runtime.Enemies().front();
            runner.Expect(breaks==3 && fang.rearArmor.intact==0 && fang.desc.hitPoints==fang.combatDefinition.maximumHitPoints &&
                fang.rearArmor.exposedRemaining==1.2f,"breaking the full set exposes the hull without killing it");
            WeaponHitRequest body;
            body.shotId=1100;
            body.targetActorId=ids[0];
            body.hitKind=RailAimHitKind::kEnemy;
            body.hitNormal={0,0,-1};
            body.baseDamage=10;
            const auto exposed=panelCollision.ApplyWeaponHit(runtime,&course,body);
            runner.Expect(std::abs(exposed.appliedDamage-17.0f)<.01f,"the exposure multiplies actual hull damage");
            ge3::Vector3 position{};
            runner.Expect(!RailLockVolley::TargetPosition(panelTokens.front().target,rail,runtime,position),
                "absent panels cannot be locked or receive a late volley");
            runtime.UpdateRearArmor(1.21f);
            runner.Expect(runtime.Enemies().front().rearArmor.intact==0 &&
                runtime.Enemies().front().rearArmor.exposedRemaining==0,"exposure ends before the rearm");
            runtime.UpdateRearArmor(4.80f);
            runner.Expect(runtime.Enemies().front().rearArmor.intact==0,
                "Fang's wings stay broken past the standard six-second rear armor rearm");
            runtime.UpdateRearArmor(3.0f);
            runner.Expect(runtime.Enemies().front().rearArmor.intact==7 &&
                !RailLockVolley::TargetPosition(panelTokens.front().target,rail,runtime,position),
                "rearm restores three panels but rejects the previous generation");
            registry.Build(query);
            const auto replacement=std::find_if(registry.Anchors().begin(),registry.Anchors().end(),[&](const auto& anchor){
                return anchor.target.kind==RailLockTargetKind::kRearPanel && anchor.target.actorId==ids[0];
            });
            if(replacement!=registry.Anchors().end()) {
                RailLockToken token;
                token.target=replacement->target;
                shots[0].shotId=1200;
                runner.Expect(panelVolley.Enqueue(std::span(&token,1),std::span(&shots[0],1),muzzle,rail,runtime,{})==1,
                    "a rebuilt panel accepts a new lock");
                for(std::int32_t i=0;i<fps*2;++i)panelVolley.Update(dt,muzzle,rail,runtime,panelCollision,&course);
                runner.Expect(runtime.Enemies().front().rearArmor.intact!=7,"the rebuilt panel breaks again");
                runtime.UpdateRearArmor(9.01f);
                runner.Expect(runtime.Enemies().front().rearArmor.intact==7,"repeat break rearms again");
            } else runner.Expect(false,"rearm registers new lock targets");
        } else runner.Expect(false,"Fang registers three panel locks");
        auto warningCheckpoint=armorCheckpoint;
        auto& warningActor=warningCheckpoint.enemies.front();
        warningActor.combatState.phase=EnemyCombatPhase::kTelegraphing;
        warningActor.combatState.canFire=true;
        warningActor.combatState.phaseElapsedSeconds=.27f;
        warningActor.behaviorState.attackIntentActive=true;
        warningActor.behaviorState.telegraphPresented=true;
        warningActor.behaviorState.attackTimeRemaining=.4f;
        warningActor.attackState.phase=EnemyAttackRuntimePhase::kTelegraphing;
        warningActor.attackState.tokenReserved=true;
        warningActor.attackState.tokenId=1;
        warningActor.attackState.emittedVolleys=0;
        runner.Expect(runtime.RestoreCheckpoint(warningCheckpoint,true,&error),"restore a live Fang warning");
        CourseCollisionSystem warningCollision;
        WeaponHitRequest warningHit;
        warningHit.hitKind=RailAimHitKind::kEnemy;warningHit.targetActorId=ids[0];
        warningHit.baseDamage=12;warningHit.damageType=WeaponDamageType::kEnergy;
        warningHit.shotId=1;warningHit.hitDistance=60;warningHit.hitNormal={0,0,1};
        warningHit.rayDirection={0,0,-1};warningHit.hitPoint={0,0,-60};
        const auto warningDamage=warningCollision.ApplyWeaponHit(runtime,&course,warningHit);
        const auto& afterHit=runtime.Enemies().front();
        runner.Expect(warningDamage.damageApplied && afterHit.combatState.hitFlash>0 &&
            afterHit.combatState.phase==EnemyCombatPhase::kTelegraphing && afterHit.combatState.canFire &&
            afterHit.combatState.phaseElapsedSeconds==.27f && afterHit.attackState.tokenReserved &&
            afterHit.behaviorState.telegraphPresented && afterHit.behaviorState.attackTimeRemaining==.4f,
            "a primary hull hit publishes impact feedback and preserves the active warning");
        runner.Expect(runtime.RestoreCheckpoint(armorCheckpoint,true,&error),"restore the original fight before hull shots");
        const auto primaryShots=uint64_t(std::ceil(runtime.Enemies()[0].desc.hitPoints/12.0f));
        for(uint64_t i=1;i<=primaryShots;++i) {
            CourseEnemyFireSafetyFrameInput settle;settle.playerDistance=distance;settle.playerSpeed=0;
            settle.railPath=&rail;settle.hasCameraPosition=true;settle.cameraPosition={cart.x,cart.y+7.8f,cart.z+17};
            settle.cameraAllowsEnemyFire=false;
            for(std::int32_t frame=0;frame<fps/4;++frame)runtime.Update(dt,settle);
            WeaponHitRequest hit;hit.shotId=i;hit.hitKind=RailAimHitKind::kEnemy;hit.targetActorId=ids[0];
            hit.baseDamage=12;hit.damageType=WeaponDamageType::kEnergy;hit.rayOrigin=muzzle;
            const auto& actor=runtime.Enemies().front();
            const auto sample=rail.Evaluate(actor.desc.spawnDistance+actor.desc.distanceOffset);
            const ge3::Vector3 center{sample.position.x+actor.desc.lateralOffset,sample.position.y+actor.desc.verticalOffset,sample.position.z};
            RailAimState aim;aim.valid=true;aim.worldRayOrigin=hit.rayOrigin;
            const ge3::Vector3 delta{center.x-hit.rayOrigin.x,center.y-hit.rayOrigin.y,center.z-hit.rayOrigin.z};
            const float length=std::sqrt(delta.x*delta.x+delta.y*delta.y+delta.z*delta.z);
            aim.worldRayDirection={delta.x/length,delta.y/length,delta.z/length};aim.maxDistance=120;
            RailWorldRaycastInput trace;trace.aim=&aim;trace.railPath=&rail;trace.spawnRuntime=&runtime;trace.includeProceduralTerrain=false;
            const auto contact=RailWorldRaycast::Query(trace);
            runner.Expect(contact.hit && contact.actorId==ids[0],"the actual primary world ray resolves the following enemy behind the cart: shot="+
                std::to_string(i)+" id="+std::to_string(actor.actorId)+" expected="+std::to_string(ids[0])+" hit="+std::to_string(contact.actorId)+
                " hp="+std::to_string(actor.desc.hitPoints)+" targetable="+std::to_string(actor.combatState.canBeTargeted)+
                " entrance="+std::to_string(actor.entranceExitState.targetable)+" depth="+std::to_string(length));
            hit.rayDirection=aim.worldRayDirection;hit.hitPoint=contact.position;hit.hitNormal=contact.normal;hit.hitDistance=contact.distance;
            const auto result=collision.ApplyWeaponHit(runtime,&course,hit);
            runner.Expect(result.damageApplied,"ordinary primary contacts damage the rear enemy through the shared receiver");
            if(i==25)runner.Expect(!result.destroyed && actor.desc.hitPoints>0,
                "the former full-hull barrage no longer defeats Fang");
        }
        sequence.Notify(runtime.ConsumeEnemyCombatEvents());
        RailLockVolley volley;RailLockToken token;token.target.actorId=ids[1];
        WeaponShot shot;shot.damageType=WeaponDamageType::kIce;shot.damage=34;shot.range=120;
        const std::int32_t lockShots=std::int32_t(std::ceil(runtime.Enemies()[1].desc.hitPoints/shot.damage));
        for(std::int32_t burst=0;burst<lockShots;++burst) {
            shot.shotId=primaryShots+1+burst;
            runner.Expect(volley.Enqueue(std::span(&token,1),std::span(&shot,1),muzzle,rail,runtime,{})==1,"a real travelling volley launches behind the moving cart");
            for(std::int32_t i=0;i<fps*2;++i)volley.Update(dt,muzzle,rail,runtime,collision,&course);
            if(burst==5)runner.Expect(runtime.Enemies()[1].desc.hitPoints>0,
                "the former full-hull lock count no longer defeats Veil");
        }
        sequence.Notify(runtime.ConsumeEnemyCombatEvents());
        for(std::int32_t i=0;i<fps*4;++i)sequence.Update(dt,distance,true,runtime,dispatcher);
        runner.Expect(sequence.EscapeActive() && !sequence.Complete(),"actual primary and lock defeats qualify escape without claiming a clear before the bridge jump");
    }
}

void TestVeilLightningWarningFraming(RegressionRunner& runner) {
    using namespace RailVeilLightning;
    constexpr float kStart = 4370.0f;
    for (float speed : {kCruiseSpeed, 74.0f}) {
        Chain attack;
        attack.Begin(kStart, speed);
        runner.Expect(attack.CameraBlend()==0 && attack.BeforeFirstStrike(),
            "the warning starts from the ordinary rear camera");
        attack.Advance(kLockSeconds, kStart + speed * kLockSeconds, speed);
        const auto lockedPositions = attack.positions;
        const float cartAtLock = attack.previousDistance;
        const float eye = attack.CameraRailDistance(cartAtLock);
        runner.Expect(attack.Locked() && attack.CameraBlend()==1.0f &&
            eye >= attack.Bounds(0).farDistance + kCameraWarningClearance,
            "the settled camera is ahead of all three rail bands when the warning locks");

        float distance = cartAtLock;
        attack.Advance(kLockedWarningSeconds-.01f,
            distance += speed * (kLockedWarningSeconds-.01f), speed);
        runner.Expect(attack.fired==0 && attack.positions==lockedPositions,
            "the complete locked warning interval precedes the first strike");
        const float warningTravel = attack.CameraRailDistance(distance) - eye;
        runner.Expect(warningTravel > (distance-cartAtLock)*.30f && warningTravel < distance-cartAtLock,
            "the camera keeps drifting with the cart during the locked warning while the footprints stay fixed");
        attack.Advance(.02f, distance += speed * .02f, speed);
        runner.Expect(attack.flashNow==1 && attack.positions==lockedPositions,
            "the first strike fires once at its locked footprint");

        const float pastBands = attack.Bounds(0).farDistance+20.0f;
        runner.Expect(attack.CameraRailDistance(pastBands) >= pastBands + kCameraFollowLead,
            "a fast cart can pass the strike footprints while the camera stays ahead");
        while (attack.age < kClearance) attack.Advance(.01f, distance += speed * .01f, speed);
        runner.Expect(attack.fired==7 && (attack.hits&4)!=0,
            "the intended last column still hits a cart that cruises through its footprint");
    }

    Chain cancelled;
    cancelled.Begin(kStart, kCruiseSpeed);
    cancelled.Advance(kLockSeconds*.5f, kStart + kCruiseSpeed * kLockSeconds*.5f, kCruiseSpeed);
    const float weight = cancelled.CameraBlend();
    cancelled.Cancel();
    runner.Expect(!cancelled.Visible() && cancelled.CameraBlend()==weight,
        "a cancelled charge clears the warning without snapping the camera");
    cancelled.Advance(kCameraCancelSeconds*2.0f, kStart, 0);
    runner.Expect(cancelled.CameraBlend()<.0001f && cancelled.fired==0 && cancelled.hits==0,
        "a cancelled charge returns smoothly and cannot emit a strike");
}

void TestPostBossCameraAndRetry(RegressionRunner& runner) {
    CourseAsset course;std::string error;
    runner.Expect(course.LoadFromFile(kRailShortCoursePath,&error) && RailPostBossSequence::Enabled(course),"the production short course opts into the boss-relative extension");
    auto fixture=course;fixture.waveDefinitions.clear();
    runner.Expect(!RailPostBossSequence::Enabled(fixture),"isolated shield and combat fixtures do not wait for a nonexistent boss");
    RailPath rail;course.ApplyToRailPath(rail);RailCameraDirector director;RailCameraDirectorFrameInput input;
    input.course=&course;input.railPath=&rail;input.distance=4400;input.deltaTime=1.0f/60;
    input.viewportWidth=1600;input.viewportHeight=900;input.sequenceView=RailPostBossSequence::RearView();
    for(std::int32_t i=0;i<=120;++i) {
        input.sequenceViewWeight=float(i)/120;
        const auto frame=director.Evaluate(input);
        const float length=frame.gameplayForward.x*frame.gameplayForward.x+frame.gameplayForward.y*frame.gameplayForward.y+frame.gameplayForward.z*frame.gameplayForward.z;
        runner.Expect(std::isfinite(length) && length>.99f && length<1.01f,"the 180 degree blend never creates a zero aim direction");
        if(i==120)runner.Expect(frame.gameplayForward.z<-.98f && frame.viewRelativeTargeting && !frame.hideVehicle,
            "rear combat uses the real stable rear camera and keeps the cart visible");
    }
    input.stableAimPresentation=true;director.AddFeedbackImpulse(3,.04f,.05f);
    runner.Expect(director.Evaluate(input).shakeAmount==0,"precision escape aiming suppresses residual impact and authored camera shake");
    RailRetryFollowState live;CourseSpawnRuntime runtime;CourseEventDispatcher dispatcher;
    live.postBoss.Update(.1f,4400,true,runtime,dispatcher);
    for(std::int32_t i=1;i<=40 && live.postBoss.CurrentPhase()!=RailPostBossSequence::Phase::kBridge;++i)
        live.postBoss.Update(.1f,4400+3.645f*i,true,runtime,dispatcher);
    runner.Expect(live.postBoss.CheckpointPending(),"bridge entry creates a dedicated checkpoint before the rear battle");
    live.postBoss.MarkCheckpointCaptured(true);
    RailRetryPresentationCheckpoint checkpoint;checkpoint.Capture(1,1,BindRailRetryFollowState(live));
    live.postBoss.Reset();runner.Expect(checkpoint.Restore(1,1,BindRailRetryFollowState(live)) && live.postBoss.Started() && live.postBoss.Anchor()==4400 && !live.postBoss.CheckpointPending(),
        "the ordinary retry follower transaction restores post-boss timing and relative scenery");
    for(std::int32_t i=0;i<150 && live.postBoss.CurrentPhase()!=RailPostBossSequence::Phase::kNotice;++i)
        live.postBoss.Update(.1f,4891,true,runtime,dispatcher);
    runner.Expect(live.postBoss.PendingCheckpointId() &&
        std::string_view(live.postBoss.PendingCheckpointId())=="REAR PURSUIT" &&
        live.postBoss.CameraWeight()==0 && runtime.Enemies().empty(),
        "the rear checkpoint precedes the camera turn and the first enemy");
    live.postBoss.MarkCheckpointCaptured(true);
    checkpoint.Capture(1,2,BindRailRetryFollowState(live));
    live.postBoss.Reset();
    runner.Expect(checkpoint.Restore(1,2,BindRailRetryFollowState(live)) &&
        live.postBoss.CurrentPhase()==RailPostBossSequence::Phase::kNotice &&
        live.postBoss.CameraWeight()==0 && !live.postBoss.CheckpointPending(),
        "retry restores the notice and captured checkpoint without replaying the miniboss");
}
