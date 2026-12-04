float RailGatlingWaveBand(float offset,float width) {
    float scaled=offset/width;
    return exp2(-scaled*scaled);
}

float RailGatlingWrappedTurns(float turns) {
    return frac(turns+.5f)-.5f;
}

// The atlas vertex supplies phase, direction in turns, layer and opacity.
// Layers are idle arcs (0), contact fronts (1) and the completion wave (2).
float4 RailGatlingRing(float2 uv,float4 material) {
    float2 p=float2(uv.x-46.5f,uv.y-.5f)*2.0f;
    float radius=length(p);
    float aa=max(fwidth(radius),.001f);
    float phase=material.x;
    float turns=atan2(p.y,p.x+1e-6f)*.1591549431f;
    float angularDistance=abs(RailGatlingWrappedTurns(turns-material.y));
    if(material.z>1.5f) {
        float front=lerp(.45f,.90f,1.0f-(1.0f-phase)*(1.0f-phase));
        float offset=radius-front;
        float core=1.0f-smoothstep(.010f,.025f+aa,abs(offset));
        float wake=exp2(-abs(offset)*lerp(16.0f,38.0f,step(0.0f,offset)));
        float heading=.65f+.35f*exp2(-angularDistance*angularDistance*32.0f);
        float fade=(1.0f-smoothstep(.12f,.98f,phase))*smoothstep(.37f,.43f,radius);
        float3 color=lerp(float3(.10f,.71f,1.0f),float3(1.04f,1.14f,1.19f),core);
        return float4(color,(core*.75f+wake*.21f)*heading*fade*material.a);
    }

    if(radius<.53f || radius>.98f)return 0;
    // The animated edge starts outside the fixed sight and fits inside its progress track.
    float outerMask=smoothstep(.69f,.723f,radius)*(1.0f-smoothstep(.81f,.85f,radius));
    if(material.z>.5f) {
        float front=angularDistance-.31f*phase;
        float spike=RailGatlingWaveBand(front,.024f);
        float wake=RailGatlingWaveBand(front+.047f,.061f);
        float fade=1.0f-smoothstep(.20f,1.0f,phase);
        float waveRadius=.752f+(.063f*spike-.016f*wake)*fade;
        float offset=radius-waveRadius;
        float filament=RailGatlingWaveBand(offset,max(.014f,aa*.62f));
        float glow=RailGatlingWaveBand(offset,.048f);
        float light=fade*(.78f*spike+.28f*wake);
        float3 color=lerp(float3(.11f,.75f,1.0f),float3(1.04f,1.14f,1.22f),filament*spike);
        return float4(color,(filament*.66f+glow*.21f)*saturate(light)*outerMask*material.a);
    }

    // Fold the four fixed arcs into one quadrant for rounded ends and open gaps.
    float2 quadrant=abs(p);
    float angle=clamp(atan2(quadrant.y,quadrant.x),.18f,1.570796327f-.18f);
    float2 closest=float2(cos(angle),sin(angle))*.68f;
    float d=length(quadrant-closest);
    float core=1.0f-smoothstep(.010f,.022f+aa,d);
    float sheath=exp2(-d*d*2000.0f);
    float cutoff=smoothstep(.53f,.57f,radius)*(1.0f-smoothstep(.90f,.98f,radius));
    float sightAlpha=saturate(core*.68f+sheath*.27f)*cutoff;
    float3 sightColor=lerp(float3(.19f,.72f,.92f),float3(.88f,.99f,1.06f),core);

    // A broad crest, a shallow trailing trough and a smaller crest travel around the sight.
    float travel=turns-phase;
    float swell=RailGatlingWaveBand(RailGatlingWrappedTurns(travel),.108f);
    float trough=RailGatlingWaveBand(RailGatlingWrappedTurns(travel+.15f),.084f);
    float echo=RailGatlingWaveBand(RailGatlingWrappedTurns(travel-.47f),.115f);
    float offset=radius-(.752f+.052f*swell-.023f*trough+.027f*echo);
    float filament=RailGatlingWaveBand(offset,max(.016f,aa*.58f));
    float glow=RailGatlingWaveBand(offset,.042f);
    float waveLight=.38f+.62f*swell+.28f*echo;
    float waveAlpha=(filament*.51f+glow*.14f)*waveLight*outerMask;
    float3 waveColor=lerp(float3(.13f,.73f,1.0f),float3(.73f,.96f,1.09f),filament*waveLight);

    // Put the fixed sight above the travelling glow and its dark contrast edge.
    float separation=exp2(-d*d*950.0f)*.25f*cutoff;
    float waveWeight=waveAlpha*(1.0f-sightAlpha);
    float edgeWeight=separation*(1.0f-sightAlpha)*(1.0f-waveAlpha);
    float alpha=sightAlpha+waveWeight+edgeWeight;
    float3 color=(sightColor*sightAlpha+waveColor*waveWeight+float3(.015f,.035f,.045f)*edgeWeight)/max(alpha,.00001f);
    return float4(color,alpha*material.a);
}

// Opening phase, signed hit intensity, remaining fraction and expiry intensity.
float4 RailBatteryCounterArc(float2 uv,float4 material) {
    const float2 p=(uv-float2(52.5f,.5f))*2.0f;
    const float radius=length(p);
    const float aa=max(fwidth(radius),.001f);
    if(radius<.49f || radius>.998f)return 0;

    const float phase=saturate(material.x);
    const float settle=smoothstep(0,.52f,phase);
    const float2 side=float2(abs(p.x),p.y);
    const float angle=atan2(side.y,side.x);
    const float arcAngle=lerp(.42f,1.02f,settle);
    const float end=clamp(angle,-arcAngle,arcAngle);
    const float arcRadius=lerp(.83f,.72f,settle);
    const float d=length(side-arcRadius*float2(cos(end),sin(end)));
    const float contact=saturate(p.x<0 ? -material.y : material.y);
    const float open=step(.000001f,material.z);
    const float flash=max(contact,open*(1.0f-smoothstep(.0f,.54f,phase)));
    const float core=RailGatlingWaveBand(d,max(.022f,aa*.77f));
    const float halo=RailGatlingWaveBand(d,.055f);
    const float arcWeight=max(open,contact);
    const float stroke=saturate(core*.93f+halo*(.16f+.38f*flash))*arcWeight;
    const float tip=RailGatlingWaveBand(abs(angle)-arcAngle,.038f)*
        smoothstep(arcRadius-.075f,arcRadius-.058f,radius)*(1.0f-smoothstep(arcRadius+.02f,arcRadius+.055f,radius));
    const float arcLight=max(stroke,tip*arcWeight*.88f);

    // Both segmented rails drain toward the top, with a thin empty track remaining visible.
    const float path=(angle+1.01f)/2.02f;
    const float cell=frac(path*7.0f);
    const float dash=smoothstep(.02f,.13f,cell)*(1.0f-smoothstep(.82f,.95f,cell));
    const float track=(1.0f-smoothstep(.980f,1.02f,abs(angle)))*dash*open*smoothstep(.17f,.56f,phase);
    const float trackFade=RailGatlingWaveBand(radius-.859f,max(aa*.75f,.018f))*track;
    const float gauge=trackFade*(1.0f-smoothstep(material.z-.028f,material.z+.012f,path));

    // A single expanding kick under the brackets marks the armor giving way.
    const float sweepRadius=lerp(.64f,.976f,smoothstep(0,1,phase));
    const float sweeping=RailGatlingWaveBand(radius-sweepRadius,.024f)*open*
        smoothstep(0,.075f,phase)*(1.0f-phase);
    const float sweepBreaks=smoothstep(.14f,.55f,abs(sin(angle*8.0f+.4f)));
    const float sparks=sweeping*lerp(.15f,.88f,sweepBreaks);

    const float3 ink=lerp(float3(1.0f,.77f,.35f),float3(1.0f,.41f,.17f),saturate(material.w));
    const float3 hot=lerp(ink,float3(1.0f,.97f,.82f),saturate(core*.42f+flash*.68f));
    const float edge=max(RailGatlingWaveBand(d,.076f)*arcWeight*.56f,trackFade*.49f);
    const float light=saturate(arcLight+gauge*.94f+sparks*.78f);
    const float shade=edge*(1.0f-light);
    const float alpha=light+shade;
    const float3 glow=(hot*arcLight+ink*gauge*.94f+float3(1.0f,.85f,.53f)*sparks*.78f)/
        max(arcLight+gauge*.94f+sparks*.78f,.00001f);
    return float4((glow*light+float3(.055f,.038f,.017f)*shade)/max(alpha,.00001f),alpha);
}
