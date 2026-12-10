void TestBasicTutorialActions(RegressionRunner& runner) {
    using Lesson=RailBasicTutorial::Lesson;using LockStep=RailBasicTutorial::LockStep;
    for(std::int32_t fps:{30,60,120}) {
        RailBasicTutorial guide;RailBasicTutorialInput in;
        in.dt=1.0f/fps;in.active=true;in.distance=260;in.targetVisible=true;
        guide.Update(in);runner.Expect(guide.Current()==Lesson::kPrimary && guide.Visible(),"first target introduces only the primary weapon");
        in.primaryHeld=true;
        for(std::int32_t f=0;f<fps;++f)guide.Update(in);
        runner.Expect(!guide.Learned(Lesson::kPrimary),"holding a blocked weapon without real shots cannot complete the lesson");
        in.primaryShots=1;
        for(std::int32_t f=0;f<fps/2;++f)guide.Update(in);
        runner.Expect(guide.Learned(Lesson::kPrimary) && guide.Success(),"accepted sustained primary fire earns confirmation");
        const float age=guide.Age();in.dt=0;guide.Update(in);
        runner.Expect(guide.Age()==age,"pause freezes confirmation and input progress");
        in.dt=1.0f/fps;in.primaryHeld=false;in.primaryShots=0;in.distance=445;in.lockTargetAvailable=true;
        for(std::int32_t f=0;f<fps*2;++f)guide.Update(in);
        runner.Expect(guide.Current()==Lesson::kLock && guide.LockPhase()==LockStep::kHold,"lock teaching follows the actual lock formation");
        in.lockHeld=true;guide.Update(in);runner.Expect(guide.LockPhase()==LockStep::kSweep,"held right button advances to sweep instruction");
        RailLockToken enemy;enemy.target.kind=RailLockTargetKind::kEnemy;enemy.target.actorId=1;
        auto projectile=enemy;projectile.target.kind=RailLockTargetKind::kProjectile;projectile.target.projectileId=7;
        std::array<RailLockToken,2> wrong{projectile,projectile},tokens{enemy,enemy};
        in.locks=wrong;guide.Update(in);runner.Expect(guide.Locks()==0,"projectile locks never masquerade as formation locks");
        in.locks=tokens;guide.Update(in);runner.Expect(guide.LockPhase()==LockStep::kRelease && !guide.Learned(Lesson::kLock),"capture alone is not successful release");
        in.distance=RailBasicTutorial::kBoostGuideStart+1;
        guide.Update(in);
        runner.Expect(guide.Current()==Lesson::kLock && guide.LockPhase()==LockStep::kRelease,
            "crossing the Q start cannot replace a usable lock exercise");
        in.lockTargetAvailable=false;
        for(std::int32_t f=0;f<fps/5;++f)guide.Update(in);
        runner.Expect(guide.Current()==Lesson::kLock && guide.Visible(),"a brief loss of sight keeps the lock instruction");
        in.lockTargetAvailable=true;guide.Update(in);
        in.locks={};in.release=tokens;in.lockHeld=false;guide.Update(in);
        runner.Expect(!guide.Learned(Lesson::kLock),"an unaccepted volley cannot complete lock instruction");
        in.volleyAccepted=true;guide.Update(in);runner.Expect(guide.Learned(Lesson::kLock) && guide.Success(),"two real enemy locks and an accepted release earn success");
        in.volleyAccepted=false;in.release={};in.targetVisible=false;in.lockTargetAvailable=false;
        in.normalSpeed=32;in.speed=40;in.rewardBoost=true;in.boostHeld=true;
        float confirmationTime=guide.Age();
        while(guide.Current()==Lesson::kLock && confirmationTime<1.5f) {
            runner.Expect(guide.Visible() && guide.Success(),"the lock launch confirmation remains visible before Q");
            guide.Update(in);confirmationTime+=in.dt;
        }
        runner.Expect(confirmationTime>=1.25f-.0001f && confirmationTime<=1.25f+in.dt+.0001f,
            "Q follows the full 1.25 second lock launch confirmation");
        runner.Expect(guide.Current()==Lesson::kBrake && guide.Visible() && !guide.Learned(Lesson::kBoost),
            "Q is offered first even with an active kill boost and E already held");
        in.distance=RailBasicTutorial::kSpeedEnd-1;in.speed=20;
        for(std::int32_t f=0;f<fps;++f)guide.Update(in);
        runner.Expect(!guide.Learned(Lesson::kBrake) && guide.Visible(),
            "speed alone cannot complete Q while the player is on the practice runway");
        in.brakeHeld=true;
        for(std::int32_t f=0;f<std::int32_t(fps*.75f);++f)guide.Update(in);
        runner.Expect(guide.Learned(Lesson::kBrake) && guide.Current()==Lesson::kBrake && guide.Success(),
            "actual braking completes Q during the kill boost");
        in.brakeHeld=false;in.speed=40;
        for(std::int32_t f=0;f<fps;++f)guide.Update(in);
        runner.Expect(guide.Visible() && guide.WaitingForRewardBoost() && guide.Current()==Lesson::kNone &&
            !guide.Learned(Lesson::kBoost),"the HUD explains why E is waiting for the active reward");
        guide.ResetAttempt();in.distance=RailBasicTutorial::kSpeedEnd+1;
        in.rewardBoost=false;in.targetVisible=true;in.speed=32;guide.Update(in);
        runner.Expect(guide.Current()==Lesson::kBoost && guide.Visible(),
            "E resumes after the reward ends beyond the runway, including with enemies on screen");
        for(std::int32_t f=0;f<fps;++f)guide.Update(in);
        runner.Expect(!guide.Learned(Lesson::kBoost),"holding E without actual acceleration does not teach it");
        in.speed=40;
        for(std::int32_t f=0;f<std::int32_t(fps*.75f);++f)guide.Update(in);
        runner.Expect(guide.Learned(Lesson::kBoost) && guide.Visible() && guide.Success(),
            "accepted manual acceleration completes the sequence");
        const auto learned=guide.LearnedMask();guide.ResetAttempt();guide.Update(in);
        runner.Expect(guide.LearnedMask()==learned && !guide.Visible(),"checkpoint retry preserves knowledge without repeating prompts");
        guide.Reset();guide.Update(in);runner.Expect(!guide.Learned(Lesson::kPrimary),"new run resets tutorial knowledge");
        in.boss=true;guide.Update(in);runner.Expect(!guide.Visible(),"boss keeps only the local interception cue");
        guide.Reset();in.boss=false;in.targetVisible=true;
        in.distance=RailBasicTutorial::kSpeedEnd-1;
        guide.Update(in);
        runner.Expect(guide.Current()==Lesson::kBrake && guide.Visible(),"Q remains available until the runway ends");
        in.distance=RailBasicTutorial::kSpeedEnd;guide.Update(in);
        runner.Expect(guide.Current()==Lesson::kBoost && guide.Visible() && !guide.Learned(Lesson::kBrake),
            "passing the runway offers E without falsely completing the missed Q lesson");
        in.distance=445;
        in.brakeHeld=false;in.lockTargetAvailable=true;in.locks=std::span<const RailLockToken>(tokens.data(),1);guide.Update(in);
        runner.Expect(guide.Current()==Lesson::kLock && !guide.Learned(Lesson::kPrimary) && guide.LockPhase()==LockStep::kRelease,
            "a real lock target opens the guide even if primary fire was skipped");
        in.release=in.locks;in.locks={};in.volleyAccepted=true;guide.Update(in);
        runner.Expect(guide.Learned(Lesson::kLock),"one accepted lock shot also teaches the control without requiring a full container");

        RailBasicTutorial skipped;RailBasicTutorialInput pass;
        pass.active=true;pass.dt=in.dt;pass.distance=445;pass.lockTargetAvailable=true;
        skipped.Update(pass);
        pass.distance=RailBasicTutorial::kBoostGuideStart+1;pass.lockTargetAvailable=false;
        for(std::int32_t f=0;f<fps/2+1;++f)skipped.Update(pass);
        runner.Expect(skipped.Current()==Lesson::kBrake && skipped.Visible() && !skipped.Learned(Lesson::kLock),
            "losing all lock targets hands off to Q without requiring a shot");
        pass.lockTargetAvailable=true;pass.normalSpeed=32;pass.speed=20;pass.brakeHeld=true;
        for(std::int32_t f=0;f<fps*2;++f)skipped.Update(pass);
        runner.Expect(skipped.Current()==Lesson::kBoost && skipped.Learned(Lesson::kBrake),
            "a returning target cannot interrupt the Q to E sequence");
        pass.brakeHeld=false;pass.boostHeld=true;pass.speed=40;pass.distance=1320;
        for(std::int32_t f=0;f<fps*2;++f)skipped.Update(pass);
        runner.Expect(skipped.Learned(Lesson::kBoost) && skipped.Current()==Lesson::kLock && !skipped.Learned(Lesson::kLock),
            "an available later practice target can reopen the skipped lesson after E");
    }
}

void TestBasicTutorialLayoutAndRunway(RegressionRunner& runner) {
    RailShooterHudDefinitionAsset definition;RailShooterHudPresentationFrame hud;hud.visible=true;
    RailBasicTutorial guide;RailBasicTutorialInput action;action.active=true;action.dt=.016f;action.targetVisible=true;action.distance=260;
    guide.Update(action);
    RailBasicTutorial brakeGuide;
    auto speedAction=action;
    speedAction.distance=RailBasicTutorial::kBoostGuideStart;
    brakeGuide.Update(speedAction);
    auto boostGuide=brakeGuide;
    speedAction.dt=.1f;speedAction.brakeHeld=true;speedAction.speed=10;speedAction.normalSpeed=20;
    for(std::int32_t i=0;i<14;++i)boostGuide.Update(speedAction);
    runner.Expect(brakeGuide.Current()==RailBasicTutorial::Lesson::kBrake &&
        boostGuide.Current()==RailBasicTutorial::Lesson::kBoost,"Q and E layout fixtures follow the live lesson sequence");
    RailShooterHudRenderInput input;input.definition=&definition;input.presentation=&hud;input.basicTutorial=&guide;
    const auto has=[](const auto& commands,std::u8string_view text) {
        const std::string value(reinterpret_cast<const char*>(text.data()),text.size());
        return std::any_of(commands.begin(),commands.end(),[&](const auto& c){return c.text.find(value)!=std::string::npos;});
    };
    for(auto size:{ge3::Vector2{320,180},ge3::Vector2{1280,720},ge3::Vector2{1600,900},ge3::Vector2{1024,768},ge3::Vector2{2560,1080}}) {
        input.viewportWidth=uint32_t(size.x);input.viewportHeight=uint32_t(size.y);
        RailShooterHudRenderer renderer;renderer.Update(input);
        runner.Expect(has(renderer.Frame().commands,u8"左クリックを長押し") && !has(renderer.Frame().commands,u8"砲台が"),"HUD teaches operation without prescribing combat tactics");
        const auto primary=std::find_if(renderer.Frame().commands.begin(),renderer.Frame().commands.end(),
            [](const auto& command){return command.text=="左クリックを長押し";});
        const auto primaryText=primary!=renderer.Frame().commands.end()?*primary:RailShooterHudDrawCommand{};
        const float responsive=(std::min)(size.x/1600.0f,size.y/900.0f);
        runner.Expect(primaryText.fontScale>=1.4f*responsive,"the action line is large enough to lead the card");
        runner.Expect(std::any_of(renderer.Frame().commands.begin(),renderer.Frame().commands.end(),[&](const auto& c) {
            return c.kind==RailShooterHudDrawCommandKind::kRectangle && c.width>=600*responsive &&
                c.height>=125*responsive && c.color.w>.8f && c.x+c.width*.5f==size.x*.5f &&
                c.y>=size.y*.17f && c.y+c.height<=size.y*.34f;
        }),"a wide, opaque card stays centered above the aiming area");
        const auto checkSpeedCard=[&](const RailBasicTutorial& speedGuide,const char* instruction,const char* key) {
            input.basicTutorial=&speedGuide;renderer.Update(input);
            const auto& commands=renderer.Frame().commands;
            runner.Expect(std::any_of(commands.begin(),commands.end(),[&](const auto& c) {
                return c.text==instruction && c.x==primaryText.x && c.y==primaryText.y && c.fontScale==primaryText.fontScale;
            }) && std::any_of(commands.begin(),commands.end(),[&](const auto& c) {
                return c.text==key && c.x<primaryText.x && c.fontScale>primaryText.fontScale;
            }),"speed lesson uses the primary tutorial's upper card and shows its keycap");
        };
        checkSpeedCard(brakeGuide,"長押しで減速","Q");
        checkSpeedCard(boostGuide,"長押しで加速","E");
        input.basicTutorial=&guide;renderer.Update(input);
        runner.Expect(renderer.Frame().commands.size()<=definition.maximumDrawCommands,"tutorial stays within the production HUD budget");
        for(const auto& c:renderer.Frame().commands)if(c.kind==RailShooterHudDrawCommandKind::kRectangle)
            runner.Expect(c.x>=0 && c.y>=0 && c.x+c.width<=size.x+1 && c.y+c.height<=size.y+1,"tutorial rectangles fit supported viewports");
        input.bossVisible=true;renderer.Update(input);
        runner.Expect(!has(renderer.Frame().commands,u8"左クリックを長押し"),"global guide yields to the boss");input.bossVisible=false;
    }
    RailBasicTutorial lockGuide;
    RailBasicTutorialInput lockAction;
    lockAction.active=true;lockAction.dt=.016f;lockAction.distance=445;lockAction.lockTargetAvailable=true;
    RailLockToken enemy;enemy.target.kind=RailLockTargetKind::kEnemy;enemy.target.actorId=1;
    RailShooterHudRenderer lockHud;
    input.basicTutorial=&lockGuide;
    const auto updateLockCard=[&](const char* instruction) {
        lockGuide.Update(lockAction);
        lockHud.Update(input);
        const auto& commands=lockHud.Frame().commands;
        const auto action=std::find_if(commands.begin(),commands.end(),[](const auto& c) {
            return c.kind==RailShooterHudDrawCommandKind::kText && c.fontScale>1.4f &&
                c.y>160 && c.y<360;
        });
        runner.Expect(action!=commands.end() && action->text==instruction,
            "each lock phase shows only the next operation, followed by the accepted release confirmation");
    };
    updateLockCard("右クリックを長押し");
    lockAction.lockHeld=true;
    updateLockCard("押したまま敵をなぞる");
    lockAction.locks=std::span{&enemy,1};
    updateLockCard("右クリックを離す");
    lockAction.release=lockAction.locks;lockAction.locks={};lockAction.lockHeld=false;lockAction.volleyAccepted=true;
    updateLockCard("ロックオン発射！");
    input.basicTutorial=&guide;
    GameSessionRuntimeState liveSession;liveSession.phase=GameSessionPhase::kPlaying;
    liveSession.courseDistance=RailBasicTutorial::kSpeedEnd-1;
    guide.Reset();action.targetVisible=true;action.distance=liveSession.courseDistance;guide.Update(action);
    input.shortRun=true;input.resultSession=&liveSession;
    RailShooterHudRenderer liveHud;liveHud.Update(input);
    const auto hasControls=[&](const auto& commands) {
        return has(commands,u8"通常攻撃") && has(commands,u8"長押しでロックオン／離して発射") &&
            has(commands,u8"長押しでブレーキ") && has(commands,u8"長押しで加速");
    };
    runner.Expect(hasControls(liveHud.Frame().commands),"all four controls are visible in the practice area");
    runner.Expect(has(liveHud.Frame().commands,u8"長押しで減速"),"the Q card and permanent controls are visible together");
    guide.Reset();
    liveSession.courseDistance=RailBasicTutorial::kSpeedEnd;
    action.distance=liveSession.courseDistance;guide.Update(action);liveHud.Update(input);
    runner.Expect(hasControls(liveHud.Frame().commands) && std::any_of(liveHud.Frame().commands.begin(),liveHud.Frame().commands.end(),
        [&](const auto& c){return c.text=="長押しで加速" && c.y<input.viewportHeight*.34f;}),
        "after missing the runway, the E card appears alongside the permanent controls");
    input.bossVisible=true;
    input.viewportWidth=640;input.viewportHeight=360;
    liveHud.Update(input);
    runner.Expect(hasControls(liveHud.Frame().commands),"all four controls remain visible in a small boss view");
    CourseAsset course;std::string error;runner.Expect(course.LoadFromFile(kRailShortCoursePath,&error),"tutorial course loads");
    const auto cooked=CourseWaveRuntimeCompiler{}.Compile(course,{});runner.Expect(cooked.succeeded,"retimed teaching course compiles");
    for(const auto& wave:cooked.program.waves)if(wave.waveGuid=="short_intercept" || wave.waveGuid=="short_finale") {
        runner.Expect(wave.triggerRailDistance>=RailBasicTutorial::kSpeedEnd,"new waves stay after the speed lesson runway");
        for(auto index:wave.actorIndices) {
            const auto& actor=cooked.program.actors[index].actor;
            const float ahead=actor.spawnDistance+actor.distanceOffset-wave.triggerRailDistance;
            runner.Expect(ahead>=45 && ahead<=120,"retimed aircraft remain ahead of their real trigger");
        }
    }
    for(float d=RailBasicTutorial::kSpeedStart;d<RailBasicTutorial::kSpeedEnd;d+=20)
        runner.Expect(!ShortRunAllowsEarlyWave(d) && !ShortRunAllowsAdaptivePatrol(d),"runway excludes promoted formations and random patrols");
}
