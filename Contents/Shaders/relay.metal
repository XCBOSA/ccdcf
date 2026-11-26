#include <metal_stdlib>
using namespace metal;

struct MeshInput {
    float3 position [[attribute(0)]];
    float4 tint [[attribute(1)]];
    float2 encoded [[attribute(2)]];
};
struct CameraData {
    float4x4 matrix;
    float4 eyeTime;
    float4 rightScale;
    float4 upScale;
    float4 forwardDir;
};
struct ObjectData {
    float4 pose;
    float4 motion;
    float4 originData;
    float4 targetData;
};
struct MeshOutput {
    float4 clip [[position]];
    float3 world;
    float3 normal;
    float3 ray;
    float3 tint;
    float2 localUV;
    float4 info;
};

float3 decodeOct(float2 v) {
    float limit = 1.0 - abs(v.x) - abs(v.y);
    float fix = max(-limit, 0.0);
    float2 direction = step(float2(0.0), v) * 2.0 - 1.0;
    return normalize(float3(v.x - direction.x * fix, limit, v.y - direction.y * fix));
}
float3 swivel(float3 p, float c, float s) {
    return float3(p.x * c - p.z * s, p.y, p.z * c + p.x * s);
}
float3 pitchOf(float3 p, float angle) {
    float t = sin(angle);
    float c = cos(angle);
    return float3(p.x, p.y * c - p.z * t, p.y * t + p.z * c);
}
float scalarHash(float2 v) {
    float3 q = fract(float3(v.xyx) * 0.1031);
    q = q + dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}
float field(float2 pt) {
    float2 i = floor(pt);
    float2 f = fract(pt);
    float2 u = f * f * (3.0 - 2.0 * f);
    float a = mix(scalarHash(i),scalarHash(i + float2(1.0,0.0)),u.x);
    float b = mix(scalarHash(i + float2(0.0,1.0)),scalarHash(i + float2(1.0,1.0)),u.x);
    return mix(a,b,u.y);
}
float3 atmosphere(float3 d) {
    float3 daylight = float3(-0.711,0.434,-0.551);
    float v = max(d.y, 0.0);
    float3 tint = mix(float3(0.78,0.67,0.52),float3(0.24,0.47,0.65),pow(v,0.51));
    float alignSun = max(dot(d, daylight),0.0);
    float halo = pow(alignSun,15.0) * 0.28 + pow(alignSun,126.0) * 0.18;
    float disk = smoothstep(0.9994,0.9998,alignSun);
    return tint + float3(1.0,0.74,0.40) * (halo + disk * 0.43);
}
float groundShadow(float2 rel, float2 size, float band) {
    float2 outside = max(abs(rel)-size,0.0);
    return 1.0 - smoothstep(0.0,band,length(outside));
}

vertex MeshOutput relayVertex(MeshInput v [[stage_in]],
                              constant CameraData &cam [[buffer(0)]],
                              constant ObjectData &obj [[buffer(1)]]) {
    float mode = floor(v.tint.a * 255.0 + 0.5);
    float part = floor(mode / 16.0);
    float mat = mode - part * 16.0;
    float3 p = v.position;
    float3 n = decodeOct(v.encoded);
    float3 c = v.tint.rgb;
    float2 uv = p.xz;
    float amount = 0.0;
    float flash = obj.originData.x;
    float dim = 1.0;
    if (mat == 7.0) {
        float3 direction = cam.forwardDir.xyz + p.x * cam.rightScale.w * cam.rightScale.xyz
            + p.y * cam.upScale.w * cam.upScale.xyz;
        return {float4(p.xy,0.99998,1.0),p,n,direction,c,uv,float4(mat,cam.eyeTime.w,0.0,1.0)};
    }
    if (part == 8.0) {
        float3 a = obj.originData.xyz;
        float3 b = obj.targetData.xyz;
        float3 forwardVec = normalize(b-a);
        float3 ref = mix(float3(0.0,1.0,0.0),float3(1.0,0.0,0.0),step(0.93,abs(forwardVec.y)));
        float3 sideVec = normalize(cross(forwardVec,ref));
        float3 upVec = cross(sideVec,forwardVec);
        uv = float2(p.x+p.y,p.z);
        p = mix(a,b,p.z)+(p.x*sideVec+p.y*upVec)*obj.targetData.w;
        c = mix(float3(1.0,0.55,0.24),float3(0.38,0.92,1.0),step(0.0,obj.originData.w));
    } else if (part == 7.0) {
        float sway = sin(obj.originData.x) * obj.originData.z;
        float kick = obj.originData.y / 0.14;
        p = p + float3(0.229 + sway * 0.009,-0.259 + abs(sway)*0.012,0.025+kick*0.045);
        p = cam.eyeTime.xyz + p.x*cam.rightScale.xyz+p.y*cam.upScale.xyz-(p.z-0.56)*cam.forwardDir.xyz;
        n = n.x*cam.rightScale.xyz + n.y*cam.upScale.xyz - n.z*cam.forwardDir.xyz;
        flash = 0.0;
    } else if (part > 0.0 || mat == 8.0) {
        float gait = obj.motion.x;
        float pace = obj.motion.y;
        float death = max(obj.motion.w - 1.0,0.0);
        float fall = smoothstep(0.12,0.72,death);
        float signSide = mix(-1.0,1.0,step(0.5,fmod(part,2.0)));
        float stepPhase = sin(gait)*pace*(1.0-fall)*signSide;
        float collapse = smoothstep(0.0,0.25,death);
        if (mat == 8.0) {
            uv = p.xz * 1.42;
            p = p + float3(0.0,0.0,fall * 0.32);
            dim = 1.0 - 0.47 * fall;
        } else {
            if (part == 2.0 || part == 3.0) {
                float3 pivot = float3(signSide * 0.29,1.24,0.006);
                float armSwing = 0.15 + 0.23 * stepPhase + 0.80*obj.originData.y - 0.48*fall;
                p = pivot + pitchOf(p-pivot,armSwing);
                n = pitchOf(n,armSwing);
            }
            if (part == 4.0 || part == 5.0) {
                float3 pivot = float3(signSide * 0.13,0.81,0.01);
                float legSwing = stepPhase * 0.50 + fall * (0.13+0.32*signSide);
                p = pivot + pitchOf(p-pivot,legSwing) + float3(0.0,max(0.0,stepPhase)*0.08,0.0);
                n = pitchOf(n,legSwing);
            }
            float ang = -fall * 1.49 + sin(death * 23.0) * collapse * (1.0 - fall) * 0.11;
            p = pitchOf(p,ang);
            n = pitchOf(n,ang);
            p = p + float3(0.0,abs(sin(gait))*0.027*pace - collapse * (1.0-fall) * 0.15,fall * 0.58);
            float3 teamTint = mix(float3(0.94,0.59,0.36), float3(0.42,0.76,0.82), step(0.0,obj.motion.z));
            if (mat == 0.0) { c = c * teamTint; }
            if (mat == 5.0) {
                c = mix(c,teamTint,0.47);
                dim = 1.0 - smoothstep(0.14,0.55,death)*0.91;
            }
            if (obj.motion.w > 0.5) { amount = 1.0 - smoothstep(0.7,1.15,death); }
        }
        p = swivel(p,obj.pose.z,obj.pose.w) + float3(obj.pose.x,0.0,obj.pose.y);
        n = swivel(n,obj.pose.z,obj.pose.w);
    }
    float4 clip = cam.matrix * float4(p,1.0);
    return {clip,p,n,p-cam.eyeTime.xyz,c,uv,float4(mat,cam.eyeTime.w,max(flash * 4.0,amount * 0.40),dim)};
}

fragment float4 relayFragment(MeshOutput v [[stage_in]]) {
    float mat = v.info.x;
    float tm = v.info.y;
    float3 d = normalize(v.ray + float3(0.0,0.000001,0.0));
    if (mat == 7.0) {
        float3 sky = atmosphere(d);
        float2 spot = d.xz / max(0.085,0.20+d.y);
        float clouds = field(spot * 2.60 + float2(tm*0.007,0.30)) * 0.67
            + field(spot * 6.6 + float2(0.85,tm * 0.005)) * 0.23
            + field(spot * 15.7 + float2(1.95,0.27)) * 0.10;
        float mask = smoothstep(0.48,0.73,clouds) * smoothstep(0.035,0.24,d.y);
        float3 cloudTint = mix(float3(0.71,0.74,0.76), float3(0.97,0.92,0.82),smoothstep(0.51,0.73,clouds));
        return float4(saturate(mix(sky,cloudTint,mask * 0.86)),1.0);
    }
    if (mat == 8.0) {
        float shadow = 1.0 - smoothstep(0.16,0.94,length(v.localUV));
        return float4(0.12,0.17,0.21,shadow*0.65*v.info.w);
    }
    if (mat == 9.0) {
        float core = pow(1.0-abs(v.localUV.x),2.4);
        return float4(mix(v.tint,float3(1.0,0.99,0.94),core),smoothstep(0.0,0.42,core));
    }
    if (mat == 6.0) {
        float2 plane = v.world.xz;
        // Remove frequencies smaller than a distant pixel before shading.
        float depthToEye = length(v.ray);
        float wave = 1.0 - smoothstep(18.0,88.0,depthToEye);
        float detail = 1.0 - smoothstep(8.0,40.0,depthToEye);
        float a = sin(dot(plane,float2(0.54,0.92)) + tm*1.16) * wave;
        float b = cos(dot(plane,float2(-1.92,0.78)) - tm*1.95) * detail;
        float t = cos(dot(plane,float2(3.22,1.56)) + tm*2.35) * detail * detail;
        float3 waterNormal = normalize(float3(a*0.071+b*0.028,1.0,b*0.049+t*0.020));
        float fresnel = 0.10 + pow(saturate(1.0+dot(d,waterNormal)),4.0)*0.78;
        float glint = pow(saturate(dot(reflect(d,waterNormal),float3(-0.711,0.434,-0.551))),58.0)*0.35;
        float3 water = float3(0.088,0.24,0.27) + float3(0.012,0.043,0.048)*a;
        return float4(saturate(mix(water,atmosphere(reflect(d,waterNormal)),fresnel)+glint),1.0);
    }
    float3 n = normalize(v.normal);
    float dep = length(v.ray);
    float2 tex = v.world.xz + v.world.y * float2(0.67,0.84);
    float wear = field(tex * 2.72);
    float grain = field(tex * 38.0);
    float rough = 0.66;
    float occlusion = 1.0;
    float3 base = v.tint * v.tint;
    if (mat == 3.0 || mat == 4.0) {
        float2 rib = abs(fract(v.world.xz * float2(0.365,0.23)) - 0.5);
        float seam = 1.0 - smoothstep(0.473,0.496,max(rib.x,rib.y));
        float nearDetail = 1.0 - smoothstep(14.0,41.0,dep);
        float streak = field(v.world.xz * float2(1.42,0.18) + 9.0);
        base = base * mix(0.80,1.07,wear) * mix(1.0,0.88+seam*0.12,nearDetail)
             * mix(0.86,1.06,streak);
        float3 pos = v.world;
        float sh0 = groundShadow(pos.xz - float2(0.42,1.05),float2(2.48,3.48),2.2);
        float sh1 = groundShadow(pos.xz - float2(-7.35,5.51),float2(1.84,3.30),1.57);
        float sh2 = groundShadow(pos.xz - float2(8.92,-3.52),float2(1.84,3.23),1.70);
        occlusion = 1.0 - max(sh0,max(sh1,sh2)) * 0.42;
        rough = 0.60;
    } else {
        base = base * mix(0.86,1.045,wear) * mix(0.96,1.043,grain);
        float stain = field(tex * float2(0.63,2.38) + 1.40);
        if (mat == 0.0) { base = mix(base,base*float3(0.91,0.64,0.47),smoothstep(0.57,0.78,stain)*0.37); }
        if (mat == 1.0) { rough = 0.30 + wear*0.16; }
        if (mat == 2.0) { rough = 0.87; }
    }
    float3 sun = float3(-0.711,0.434,-0.551);
    float3 hdir = normalize(sun - d + float3(0.0001,0.001,0.0));
    float diffuse = max(dot(n,sun),0.0);
    float rim = pow(saturate(1.0+dot(n,d)),3.0);
    float spec = pow(max(dot(n,hdir),0.0),mix(62.0,5.0,rough)) * mix(0.31,0.044,rough);
    float hemi = n.y * 0.5 + 0.5;
    float3 ambient = mix(float3(0.27,0.34,0.39),float3(0.53,0.64,0.75),hemi);
    float3 lit = base * (ambient + float3(1.0,0.80,0.63) * 0.80 * diffuse) * occlusion;
    lit = lit + (spec * float3(1.0,0.87,0.73) + rim * float3(0.088,0.128,0.165)*0.34) * occlusion;
    if (mat == 5.0) { lit = mix(lit,base * 1.52,v.info.w); }
    lit = lit + float3(0.49,0.71,0.83)*v.info.z*0.15;
    float3 encoded = sqrt(max(lit,0.0));
    float mist = smoothstep(19.0,112.0,dep)*0.67;
    return float4(saturate(mix(encoded,float3(0.62,0.69,0.70),mist)),1.0);
}
