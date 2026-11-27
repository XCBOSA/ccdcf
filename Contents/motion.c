#include "motion.h"
#include <math.h>

float relay_step_length(float pace) {
    return .54f+.64f*relay_clamp(0.f,pace,1.f);
}
float relay_angle_delta(float from,float to) {
    return remainderf(to-from,2.f*PI_F);
}
static void leg(float phase,float stride,float gain,float hip,float *upper,float *lower) {
    const float stance=.60f,y0=.813f,z0=.015f,ankle_y=.094f,ankle_z=.019f;
    const float thigh=.32379f,shin=.39881f;
    float t=phase-floorf(phase),y=0,z=0;
    if (t<stance) {
        /* Contact: the ankle travels backwards at exactly the centre's speed
           for a steady gait. Only the unloaded foot moves forward. */
        z=(t-.5f*stance)*stride;
    } else {
        float swing=(t-stance)/(1.f-stance);
        float recover=swing*swing*swing*(10.f+swing*(-15.f+6.f*swing));
        z=(.5f*stance-stance*recover)*stride;
        float toe=sinf(PI_F*swing);
        y=toe*toe*(.055f+.083f*gain);
    }
    float vertical=hip+y0-ankle_y-y*gain,fore=z0-ankle_z-z*gain;
    float r=relay_clamp(.20f,hypotf(vertical,fore),thigh+shin-.001f);
    float tilt=atan2f(fore,vertical);
    float a=acosf(relay_clamp(-1.f,(thigh*thigh+r*r-shin*shin)/(2.f*thigh*r),1.f));
    float b=acosf(relay_clamp(-1.f,(thigh*thigh+shin*shin-r*r)/(2.f*thigh*shin),1.f));
    *upper=tilt+a-.1052f;
    *lower=b-PI_F+.2004f;
}
RelayLegs relay_legs(float gait,float pace) {
    RelayLegs out={0};
    if (pace<=.005f) return out;
    float gain=relay_clamp(0.f,pace*2.8f,1.f);
    float phase=gait/(2.f*PI_F),stride=relay_step_length(pace);
    out.hip=gain*(-.063f+.013f*cosf(4.f*PI_F*phase));
    leg(phase,stride,gain,out.hip,&out.thigh_l,&out.shin_l);
    leg(phase+.5f,stride,gain,out.hip,&out.thigh_r,&out.shin_r);
    return out;
}
