# Tide Relay / Stormdeck 美术资源

所有场景、角色、装备和界面几何由本项目生成。下列两张运行纹理由 ImageGen 为本项目生成；不来自第三方游戏，也不是验收截图。

- `Contents/Assets/sky.rgb`：2048 × 680；海面天空以及水面反射共用。SHA-256 `0a23c4bdd59c0581f2b9e08d50317a612d0afff17abbf763160de2776c4eba7d`。
- `Contents/Assets/surfaces.rgb`：1024 × 1024；自左上顺序排列防滑钢板、涂装钢板、织物、裸钢四种材质。SHA-256 `8e006ef16511278f85ae9d9e808b1b3bd466fe4f2f3a4a1fa590b42e035f4ccc`。

文件是无头部、按行存储的 8 位 sRGB 三通道数据，在游戏初始化时读取并上传一次。重打包使用 `sh scripts/pack-textures.sh sky.png surfaces.png path/to/new-output`，需要 ImageMagick；实际游戏不依赖打包工具。

## 生成提示词

### 天空

```text
Use case: photorealistic-natural
Asset type: a real-time 3D game's original panoramic sky environment texture, not a game screenshot.
Subject: expansive North Atlantic coastal blue-hour and late golden-hour sky over an open sea horizon; sculptural layered stratocumulus, warm light breaking through a cloud bank in the left third, slate-blue upper sky, muted peach underlight, real thin veils of sea haze. A few distant low rocky islands at sea level for scale only, no foreground.
Composition: exact clean level horizon at 72% from the top. Sky fills everything above it. Calm, extremely distant open ocean fills the bottom, no objects. Wide 2:1 or wider equirectangular-style panorama, straight horizon and uniform panoramic projection, suitable for environment mapping. Keep black clipping and HDR blowout out of the photo; the main warm sky opening has definition. Horizontal left and right edges are both cool marine cloud cover of matching shade to allow a clean wrap.
Materials: richly resolved cloudy detail, realistic atmospheric scattering and aerial perspective. Natural camera colors with warm highlights and cool soft shadows. No painted look, no miniature, no foreground land, buildings, ships, personnel, text, UI, logos, decorative framing, or watermark.
```

### 环境材质

```text
Use case: photorealistic-natural
Asset type: one square production material atlas for an original 3D marine industrial arena, four perfectly equal quadrants in a precise 2x2 grid with cuts at 50% x and 50% y, fill to the outer edge. Each quadrant is a straight-on orthographic flat base-color photographic scan of a material, suitable for repeating inside its own quadrant. No margins, no captions, no dividing lines, no perspectives, no stray objects.
Top left: weathered charcoal grey non-slip industrial steel deck, dense orderly raised diamond checkering, thin pale salt deposits in recesses, scuffed polished tops, fine oxidized patches, restrained near-neutral mid-grey variation, repeating scale, no glossy puddle.
Top right: desaturated graphite-grey painted ship steel panels, grungy fine pitting, short subtle worn scratches, intermittent small primer and iron oxidation patches, sponge mottling, no broad seams, no protrusions, no large focal scratches. The game will procedurally tint this swatch.
Bottom left: dark grey woven ballistic nylon composite, macro plain-weave fibers with fine cordura texture, restrained real wear in creases but fully flat, no seams, no holes, neutral grey.
Bottom right: real bare brushed gunmetal with faint tight directional abrasion and thin pale machined scratch threads, cold neutral grey, flat and even, weighty slightly oxidized industrial steel. No recognizable objects.
Lighting: uniform diffuse cross-polarized scanner illumination, no shadows or baked highlights or camera vignette. Make all four swatches crisp, neutral in chroma and mid-value; natural gritty microstructure suitable for a real game, not vector art, not miniature, not painterly. No text, logos, or watermarks.
```
