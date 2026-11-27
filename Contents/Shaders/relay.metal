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
    float4 legs;
    float4 stance;
};
struct SunData {
    float4x4 lightMatrix;
    float4 lightDir;
    float4 shadowTexel;
};
struct MeshOutput {
    float4 clip [[position]];
    float3 world;
    float3 normal;
    float3 ray;
    float3 tint;
    float2 localUV;
    float4 info;
    float3 surfacePoint;
    float3 surfaceNormal;
    float role;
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
float2 skyCoord(float3 rayDir) {
    float x = fract(atan2(rayDir.x,-rayDir.z) * 0.15915494 + 0.237);
    float y = 0.927 - atan2(rayDir.y,length(rayDir.xz)) * 0.578;
    return float2(x,clamp(y,0.003,0.920));
}
float3 daySky(float3 rgb,float3 d) {
    // All longitude lines meet at zenith. Do not stretch one scanline into a cap.
    return mix(rgb,float3(0.251,0.448,0.686),smoothstep(0.87,0.998,d.y));
}
float seamWeight(float longitude) {
    // Blend the two measured edges rather than expecting a sampler's wrap
    // mode to stitch different cloud shapes. Both sides converge at the join.
    return 0.5*(1.0-smoothstep(0.0,0.123,min(longitude,1.0-longitude)));
}
float2 materialCoord(float3 p,float3 n,float tag,float role) {
    float3 an = abs(n);
    float2 xy = p.xy;
    if (an.x > an.z) { xy = p.zy; }
    if (an.y >= max(an.x,an.z)) { xy = p.xz; }
    float scale = 0.51;
    float2 cell = float2(0.5,0.0);
    if (tag == 1.0) { cell = float2(0.5,0.5);scale = 0.84; }
    if (tag == 2.0) { cell = float2(0.0,0.5);scale = 1.82; }
    if (tag == 3.0 || tag == 4.0) { cell = float2(0.0,0.0);scale = 1.21; }
    if (role > 0.5) { scale = scale * 3.8; }
    return cell + float2(0.008) + fract(xy * scale) * 0.484;
}
float3 toneMap(float3 v) {
    float3 c = v * (2.51 * v + 0.03) / (v * (2.43 * v + 0.59) + 0.14);
    return sqrt(saturate(c));
}
float3 directBRDF(float3 base,float rough,float metalness,float3 n,float3 v,float3 light) {
    float3 h = normalize(v + light + float3(0.00001,0.00002,0.0));
    float nl = saturate(dot(n,light));
    float nv = max(saturate(dot(n,v)),0.06);
    float nh = saturate(dot(n,h));
    float vh = saturate(dot(v,h));
    float a = rough * rough;
    float aa = a * a;
    float denom = nh * nh * (aa - 1.0) + 1.0;
    float distr = aa / (3.14159265 * denom * denom);
    float k = (rough + 1.0) * (rough + 1.0) * 0.125;
    float geom = (nl / (nl * (1.0-k) + k)) * (nv / (nv * (1.0-k) + k));
    float3 f0 = mix(float3(0.04),base,metalness);
    float3 fres = f0 + (1.0 - f0) * pow(1.0 - vh,5.0);
    return ((1.0 - fres) * base * (1.0 - metalness) * 0.31831
        + distr * geom * fres / max(0.012,4.0 * nv * nl)) * nl;
}

vertex MeshOutput relayVertex(MeshInput v [[stage_in]],
                              constant CameraData &cam [[buffer(0)]],
                              constant ObjectData &obj [[buffer(1)]]) {
    float mode = floor(v.tint.a * 255.0 + 0.5);
    float part = floor(mode / 16.0);
    float mat = mode - part * 16.0;
    float3 p = v.position;
    float3 n = decodeOct(v.encoded);
    float3 surfaceNormal = n;
    float3 c = v.tint.rgb;
    float2 uv = p.xz;
    float amount = 0.0;
    float flash = obj.originData.x;
    float dim = 1.0;
    if (mat == 12.0) {
        float3 world = obj.originData.xyz + (p.x-0.5)*obj.originData.w*cam.rightScale.xyz +
            (p.y-0.5)*obj.originData.w*0.17*cam.upScale.xyz;
        float4 clip = cam.matrix * float4(world,1.0);
        return {clip,world,n,world-cam.eyeTime.xyz,c,p.xy,
            float4(mat,obj.targetData.x,obj.targetData.y,obj.motion.z),p,n,part};
    }
    if (mat == 14.0) {
        return {float4(p.xy,0.0,1.0),p,n,p,c,p.xy,
            float4(mat,obj.originData.x,obj.originData.y,0.0),p,n,part};
    }
    if (cam.forwardDir.w > 0.5 && mat == 8.0) {
        return {float4(2.0,2.0,2.0,1.0),p,n,p,c,uv,float4(mat,0.0,0.0,1.0),p,n,part};
    }
    if (mat == 7.0) {
        float3 direction = cam.forwardDir.xyz + p.x * cam.rightScale.w * cam.rightScale.xyz
            + p.y * cam.upScale.w * cam.upScale.xyz;
        return {float4(p.xy,0.99998,1.0),p,n,direction,c,uv,float4(mat,cam.eyeTime.w,0.0,1.0),p,n,part};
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
        p = p + float3(0.202 + sway * 0.009,-0.245 + abs(sway)*0.012,0.025+kick*0.045);
        p = cam.eyeTime.xyz + p.x*cam.rightScale.xyz+p.y*cam.upScale.xyz-(p.z-0.56)*cam.forwardDir.xyz;
        n = n.x*cam.rightScale.xyz + n.y*cam.upScale.xyz - n.z*cam.forwardDir.xyz;
        flash = 0.0;
    } else if (part > 0.0 || mat == 8.0) {
        float gait = obj.motion.x;
        float pace = obj.motion.y;
        float death = max(obj.motion.w - 1.0,0.0);
        float fall = smoothstep(0.12,0.72,death);
        float signSide = mix(-1.0,1.0,step(0.5,fmod(part,2.0)));
        float collapse = smoothstep(0.0,0.33,death);
        if (mat == 8.0) {
            uv = p.xz * 1.42;
            p = p + float3(0.0,0.0,fall * 0.32);
            dim = 1.0 - 0.47 * fall;
        } else {
            if (part == 2.0 || part == 3.0) {
                float3 pivot = float3(signSide * 0.254,1.26,0.012);
                float armSwing = sin(gait) * pace * 0.044 + 0.20*obj.originData.y - 0.34*fall;
                p = pivot + pitchOf(p-pivot,armSwing);
                n = pitchOf(n,armSwing);
            }
            if (part == 9.0 || part == 10.0) {
                float3 knee = float3(signSide * 0.123,0.491,-0.019);
                float bend = mix(obj.legs.y,obj.legs.w,step(0.0,signSide))*(1.0-fall) - fall*(0.24+0.16*signSide);
                p = knee + pitchOf(p-knee,bend);
                n = pitchOf(n,bend);
            }
            if (part == 4.0 || part == 5.0 || part == 9.0 || part == 10.0) {
                float3 pivot = float3(signSide * 0.123,0.813,0.015);
                float legSwing = mix(obj.legs.x,obj.legs.z,step(0.0,signSide))*(1.0-fall) + fall*(0.14+0.21*signSide);
                p = pivot + pitchOf(p-pivot,legSwing);
                n = pitchOf(n,legSwing);
                float lowerTurn = obj.stance.y * (1.0-fall);
                p = swivel(p,cos(lowerTurn),sin(lowerTurn));
                n = swivel(n,cos(lowerTurn),sin(lowerTurn));
            }
            float ang = -fall * 1.46 - collapse * (1.0-fall) * 0.107;
            p = pitchOf(p,ang);
            n = pitchOf(n,ang);
            p = p + float3(0.0,obj.stance.x*(1.0-fall)+fall*.070,fall*0.44);
            float3 teamTint = mix(float3(0.91,0.35,0.23), float3(0.17,0.79,0.76), step(0.0,obj.motion.z));
            if (mat == 11.0) { c = mix(c,teamTint,0.84); }
            if (mat == 13.0) { c = c * mix(float3(1.0,1.0,1.0),float3(0.63,0.58,0.55),obj.stance.z); }
            if (mat == 5.0) {
                c = mix(c,teamTint,0.68);
                dim = 1.0 - smoothstep(0.14,0.55,death)*0.91;
            }
            if (obj.motion.w > 0.5) { amount = 1.0 - smoothstep(0.7,1.15,death); }
        }
        p = swivel(p,obj.pose.z,obj.pose.w) + float3(obj.pose.x,0.0,obj.pose.y);
        n = swivel(n,obj.pose.z,obj.pose.w);
    }
    float4 clip = cam.matrix * float4(p,1.0);
    return {clip,p,n,p-cam.eyeTime.xyz,c,uv,float4(mat,cam.eyeTime.w,max(flash * 4.0,amount * 0.40),dim),
        v.position,surfaceNormal,part};
}

fragment float4 relayFragment(MeshOutput v [[stage_in]],
    constant SunData &sun [[buffer(0)]],
    texture2d<float> surfaces [[texture(0)]],sampler surfaceSampler [[sampler(0)]],
    texture2d<float> panorama [[texture(1)]],sampler panoramaSampler [[sampler(1)]],
    depth2d<float> occluders [[texture(2)]],sampler compareSampler [[sampler(2)]]) {
    float mat = v.info.x;
    float tm = v.info.y;
    float3 d = normalize(v.ray + float3(0.0,0.000001,0.0));
    if (mat == 12.0) {
        float2 uv = v.localUV;
        float x = saturate((uv.x-0.035)*1.07527);
        float inside = step(0.036,uv.x)*step(uv.x,0.964)*step(0.20,uv.y)*step(uv.y,0.80);
        float3 team = mix(float3(1.0,0.38,0.27),float3(0.26,0.95,0.81),step(0.0,v.info.w));
        float3 fill = mix(float3(0.23,0.28,0.31),float3(0.98,0.83,0.65),step(x,v.info.z));
        fill = mix(fill,team,step(x,v.info.y)*step(0.001,v.info.y));
        return float4(mix(float3(0.037,0.067,0.082),fill,inside),0.94);
    }
    if (mat == 14.0) {
        float2 edges = abs(v.localUV);
        float ring = smoothstep(0.52,1.04,max(edges.x,edges.y*0.98));
        return float4(0.82,0.05,0.085,ring*saturate(v.info.y*0.69+v.info.z*0.51));
    }
    if (mat == 7.0) {
        float2 skyUV = skyCoord(d);
        float3 rawSky = panorama.sample(panoramaSampler,skyUV).rgb;
        float seam = seamWeight(skyUV.x);
        if (seam > 0.0) {
            rawSky = mix(rawSky,panorama.sample(panoramaSampler,float2(1.0-skyUV.x,skyUV.y)).rgb,seam);
        }
        float3 color = daySky(rawSky,d);
        if (d.y < 0.0) {
            // The geometric sea ends before infinity; continue its far-field
            // color beyond that edge instead of projecting the photo's ocean.
            color = mix(float3(0.062,0.174,0.193),color*0.83,0.935);
        }
        return float4(color,1.0);
    }
    if (mat == 8.0) {
        float shadow = 1.0 - smoothstep(0.16,0.94,length(v.localUV));
        return float4(0.07,0.09,0.10,shadow*0.37*v.info.w);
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
        float wv = field(plane * 0.084 + float2(tm * 0.043,-tm * 0.022));
        float a = sin(dot(plane,float2(0.78,0.59)) + tm*1.16 + wv*4.40) * wave;
        float b = cos(dot(plane,float2(-1.92,0.78)) - tm*1.95 + wv*2.80) * detail;
        float t = cos(dot(plane,float2(3.22,1.56)) + tm*2.35) * detail * detail;
        float3 waterNormal = normalize(float3(a*0.081+b*0.039,1.0,b*0.069+t*0.025));
        float3 r = reflect(d,waterNormal);
        float fres = 0.035 + pow(saturate(1.0+dot(d,waterNormal)),5.0)*0.90;
        float glint = pow(saturate(dot(r,sun.lightDir.xyz)),74.0)*0.40;
        float3 blue = float3(0.062,0.174,0.193) + float3(0.01,0.017,0.02)*a;
        float2 reflectUV = skyCoord(r);
        float3 reflectSky = panorama.sample(panoramaSampler,reflectUV).rgb;
        float seam = seamWeight(reflectUV.x);
        if (seam > 0.0) {
            reflectSky = mix(reflectSky,panorama.sample(panoramaSampler,float2(1.0-reflectUV.x,reflectUV.y)).rgb,seam);
        }
        float3 waves = mix(blue,daySky(reflectSky,r)*0.83,fres) + glint;
        return float4(saturate(waves),1.0);
    }
    float3 n = normalize(v.normal);
    float dep = length(v.ray);
    float2 tex = materialCoord(v.surfacePoint,normalize(v.surfaceNormal),mat,v.role);
    float3 texel = surfaces.sample(surfaceSampler,tex).rgb;
    float focus = 1.0 - smoothstep(13.0,44.0,dep);
    float3 optical = mix(float3(0.50,0.50,0.50),texel,0.38 + 0.62 * focus);
    float pigment = dot(texel,float3(0.213,0.715,0.072));
    float rough = 0.56 + 0.10 * (0.50 - pigment);
    float metalness = 0.14;
    float occlusion = 1.0;
    float3 base = v.tint * v.tint * optical * optical * 4.40;
    if (v.role > 0.5 && mat == 0.0) { base = mix(v.tint*v.tint,base,0.35); }
    if (mat == 1.0) { rough = 0.27 + (1.0-pigment)*0.24;metalness = 0.70; }
    if (mat == 2.0) { rough = 0.84;metalness = 0.03;base = max(base,v.tint*v.tint*0.49); }
    if (mat == 3.0 || mat == 4.0) {
        float2 plate = abs(fract(v.world.xz * float2(0.5,0.333333)) - 0.5);
        float seam = smoothstep(0.475,0.497,max(plate.x,plate.y));
        float variation = field(v.world.xz*0.255);
        base = mix(v.tint*v.tint,base,0.48) * mix(0.79,1.11,variation) * (1.0 - seam*focus*0.37);
        metalness = 0.24;
        rough = mix(0.74,0.47,smoothstep(0.24,0.65,pigment));
        if (mat == 4.0) { base = mix(base,v.tint*v.tint,0.74); metalness = 0.06;rough = 0.58; }
    } else {
        if (mat == 0.0 && v.role < 0.5) { occlusion = mix(0.69,1.0,smoothstep(0.0,0.82,v.world.y)); }
    }
    if (mat == 10.0) {
        rough = 0.19; metalness = 0.52;
        base = v.tint*v.tint*0.39;
    }
    if (mat == 11.0) {
        rough = 0.58; metalness = 0.0;
        base = mix(v.tint*v.tint,base,0.23);
    }
    if (mat == 13.0 || mat == 15.0) {
        rough = 0.72;metalness = 0.0;base = v.tint*v.tint*0.87;
    }
    float3 light = sun.lightDir.xyz;
    float4 proj = sun.lightMatrix * float4(v.world+n*0.037,1.0);
    float2 shadowUV = proj.xy * float2(0.5,-0.5) + 0.5;
    float shade = 1.0;
    if (v.role != 7.0 && max(abs(proj.x),abs(proj.y)) < 0.985) {
        float pix = sun.shadowTexel.x * 1.45;
        float z = proj.z - mix(0.00042,0.00132,1.0-saturate(dot(n,light)));
        shade = (occluders.sample_compare(compareSampler,shadowUV+float2(-pix,-pix),z)
            + occluders.sample_compare(compareSampler,shadowUV+float2(pix,-pix),z)
            + occluders.sample_compare(compareSampler,shadowUV+float2(-pix,pix),z)
            + occluders.sample_compare(compareSampler,shadowUV+float2(pix,pix),z)) * 0.25;
    }
    float hemi = n.y * 0.5 + 0.5;
    float rim = pow(saturate(1.0+dot(n,d)),3.0);
    float3 ambient = mix(float3(0.20,0.231,0.26),float3(0.43,0.53,0.64),hemi);
    float3 envReflection = mix(float3(0.23,0.25,0.27),float3(0.36,0.47,0.57),saturate(reflect(d,n).y+0.22));
    float3 lit = (base * ambient * (1.0-metalness*0.64) +
        mix(float3(0.034),base,metalness) * envReflection * (0.29 + rim * 1.38)) * occlusion;
    lit = lit + directBRDF(base,rough,metalness,n,-d,light) * float3(3.41,3.18,2.91) * shade;
    if (mat == 5.0) { lit = lit * 0.13 + v.tint*v.tint * 2.40 * v.info.w; }
    lit = lit + float3(0.51,0.67,0.83)*v.info.z*0.16;
    float3 encoded = toneMap(lit);
    float fog = smoothstep(20.0,132.0,dep)*0.75;
    return float4(mix(encoded,float3(0.45,0.50,0.55),fog),1.0);
}
