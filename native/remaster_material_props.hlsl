// Middle scale of small objects: .3 to 3 m, what the usual zoom shows of canvas, weathered wood, rope, iron, clay and leather.
// remaster_material.hlsl calls it once per pixel and owns the fade with the distance and the brightness. No texture is read.
// at: metres, x along the grain. dx, dy: its steps per pixel. piece: -1..1 per painted plank, 0 where there is none.
// Every wave goes to its mean before it gets as fine as three pixels, so nothing can shimmer.

float PropFade(float metres, float pixel) { return saturate(1.6 - 4.8 * pixel / metres); }

// Slow patches without a period one could see, about -1..1.
float PropPatch(float2 p, float metres, float pixel)
{
    p *= 6.283185 / metres;
    float a = sin(p.x + 1.7 * sin(p.y * .61 + 1.3)) * sin(p.y * .83 + 1.4 * sin(p.x * .47 + .6));
    float b = sin(p.x * 1.9 - p.y * 1.3 + 2.1 * sin(p.x * .7 + p.y * .5));
    return (a * 1.1 + b * .35 * PropFade(metres * .45, pixel)) * PropFade(metres, pixel);
}

void PropMiddle(float kind, float2 at, float2 dx, float2 dy, float piece, inout float3 tone, inout float2 slope, inout float gloss)
{
    float pixel = sqrt(max(dot(dx, dx), dot(dy, dy)));
    [branch] if (kind == 7)
    {
        // Canvas hangs in broad folds; its light and dark side come from the slope and, for shaded cloth, from the tone.
        float bend = 1.1 * sin(at.x * 1.9 + .7) + .5 * sin(at.x * 4.3), turn = at.y * 6.9 + bend, fade = PropFade(.9, pixel);
        float fold = sin(turn), side = cos(turn);
        slope.y += side * .34 * fade;
        slope.x += side * .10 * cos(at.x * 1.9 + .7) * fade;
        float patch = PropPatch(at + 3.7, 2.3, pixel), stain = PropPatch(at.yx * 1.3 + 9.1, 1.1, pixel);
        // Seams every 1.2 m: a dark line as wide as a pixel, weaker where it would be thinner.
        float far_ = abs(frac(at.x / 1.2) - .5) * 1.2, width = max(pixel, .03);
        float seam = saturate(1.5 - far_ / width) * min(1, .05 / width);
        tone *= 1.035f + fold * .11 * fade - seam * .30;  // the seams and stains take as much as this gives
        // Bleached by the sun, browned by rain.
        tone *= 1 + patch * float3(.10, .10, .12) - saturate(stain - .25) * float3(.10, .17, .28);
        gloss *= 1 + fold * .3 * fade;
    }
    else [branch] if (kind == 11 || kind == 3)
    {
        // One plank silver from the sun, its neighbour still brown, another damp and dark.
        float pale = saturate(piece), damp = saturate(-piece), patch = PropPatch(at * float2(.45, 1.2), 1.2, pixel);
        tone *= 1 + piece * .26 + pale * float3(-.05, .01, .09) - damp * float3(0, .03, .07) + patch * .10;
        slope.y += piece * .10;  // no two lie quite level
        gloss *= 1 + damp * .7 - pale * .4;
    }
    else [branch] if (kind == 6)
    {
        // Rust in patches; bare places between them mirror more.
        float patch = PropPatch(at, .9, pixel), rust = saturate(patch * 1.4 - .15);
        tone *= 1 + rust * float3(.24, -.06, -.26) - saturate(-patch) * .04;
        gloss *= 1 - rust * .7 + saturate(-patch) * .6;
    }
    else [branch] if (kind == 9 || kind == 12)
    {
        float patch = PropPatch(at, kind == 9 ? .8 : 1.1, pixel);
        tone *= 1 + patch * float3(.10, .11, .13);
        gloss *= 1 + patch * .4;
    }
    else if (kind == 10)
        tone *= 1 + PropPatch(at, .7, pixel) * float3(.09, .12, .14) + sin(at.x * 21) * .04 * PropFade(.3, pixel);
}
