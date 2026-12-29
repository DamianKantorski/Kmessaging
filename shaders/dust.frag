#version 440
// A bubble falling to dust (qml/DustEffect.qml): the picture of it is cut into
// grains; a front runs over it, uneven by a noise, and what it has passed is
// carried off by the wind, thins out and fades.
//
// A fragment shader can only ask which grain has come to this pixel, not move
// grains about. So the grains are dealt out to a few layers, each with one
// velocity: for each layer there is one place this pixel's grain can have come
// from, and it counts if the grain there is of that layer.
//
// After a change: tools/bake-shaders.sh (the .qsb is what the app loads).

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float time;     // 0 whole .. 1 gone
    float grain;    // px
    float seed;
    vec2 wind;      // px in a grain's life; x is not 0
    vec2 size;      // of this item, px
    vec4 shot;      // where the picture is in it: x, y, width, height
};
layout(binding = 1) uniform sampler2D source;

const int LAYERS = 16;
const float SWEEP = 0.7;    // the front's way over the bubble, in lives of a grain
const float UNEVEN = 0.45;  // how much the noise holds it up

float hash(vec2 p)
{
    vec3 q = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

vec2 slope(vec2 corner)
{
    float a = 6.2831853 * hash(corner);
    return vec2(cos(a), sin(a));
}

// simplex noise in two dimensions, -1 .. 1
float simplex(vec2 p)
{
    const float F = 0.36602540378;  // (sqrt(3) - 1) / 2
    const float G = 0.21132486541;  // (3 - sqrt(3)) / 6
    vec2 i = floor(p + (p.x + p.y) * F);
    vec2 a = p - i + (i.x + i.y) * G;
    vec2 o = a.x > a.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0);
    vec2 b = a - o + G;
    vec2 c = a - 1.0 + 2.0 * G;
    vec3 f = max(0.5 - vec3(dot(a, a), dot(b, b), dot(c, c)), 0.0);
    f *= f * f * f;
    return 70.0 * dot(f, vec3(dot(a, slope(i)), dot(b, slope(i + o)), dot(c, slope(i + 1.0))));
}

// when the front gets to a place of the picture, without the noise; it comes
// from the side the wind blows to
float front(vec2 q)
{
    float x = q.x / shot.z;
    return SWEEP * (wind.x > 0.0 ? 1.0 - x : x);
}

// and with it, the same for a whole grain
float start(vec2 q)
{
    vec2 middle = (floor(q / grain) + 0.5) * grain;
    return front(middle) + UNEVEN * (0.5 + 0.5 * simplex(middle / 34.0 + seed));
}

bool inside(vec2 q)
{
    return q.x >= 0.0 && q.y >= 0.0 && q.x < shot.z && q.y < shot.w;
}

void main()
{
    vec2 p = qt_TexCoord0 * size - shot.xy;
    float now = time * (SWEEP + UNEVEN + 1.0);

    float uneven = 0.5 + 0.5 * simplex(p / 34.0 + seed);
    vec2 swirl = 26.0 * vec2(simplex(p / 70.0 + seed + 7.0), simplex(p / 70.0 + seed + 19.0));
    float since = now - front(p) - UNEVEN * uneven;

    float dust = 0.0;
    vec2 from = p;
    if (since > 0.0) {
        for (int i = 0; i < LAYERS; ++i) {
            vec2 of = vec2(float(i) * 7.0 + 1.0, seed + 3.0);
            vec2 v = vec2(wind.x * (0.45 + 1.1 * hash(of)), wind.y * (0.2 + 1.5 * hash(of + 11.0)));
            // it sets off from rest, so it is v * age^2 away; the further it
            // is, the later the front was there: a quadratic for its age
            float k = SWEEP / shot.z * abs(v.x);
            float age = (sqrt(1.0 + 4.0 * k * since) - 1.0) / (2.0 * k);
            if (age > 1.15)
                continue;
            vec2 q = p - (v + swirl) * age * age;
            if (!inside(q))
                continue;
            float own = hash(floor(q / grain) + seed);
            if (int(own * float(LAYERS)) != i)
                continue;
            float a = now - start(q);
            if (a <= 0.0)
                continue;
            float left = 1.0 - smoothstep(0.3, 1.0, a * (0.85 + 0.5 * fract(own * 97.0)));
            float r = mix(0.8, 0.3, smoothstep(0.0, 0.6, a));
            float round = 1.0 - smoothstep(r - 0.18, r, length(fract(q / grain) - 0.5));
            if (left * round > dust) {
                dust = left * round;
                from = q;
            }
        }
    }

    float whole = inside(p) && now <= start(p) ? 1.0 : 0.0;
    vec4 rest = texture(source, p / shot.zw) * whole;
    vec4 grains = texture(source, from / shot.zw) * dust;
    fragColor = (grains + rest * (1.0 - grains.a)) * qt_Opacity;
}
