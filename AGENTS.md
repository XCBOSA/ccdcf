# Tide Relay production standard

- Work and submit directly on `main`; do not create review or feature branches. Verify the actual project before pushing.

- The visual target is detailed, realistic high-definition 3D: believable materials and light, rounded hard-surface characters, and a legible industrial setting. Voxel, pixel-art, and box-only placeholder scenes do not meet this target. All geometry, materials, iconography, and equipment must be original; no third-party shooter assets or exact map recreations.
- The start control must respond to the first tap, promptly show visible feedback, and either present a working match or provide a clear error and retry. Treat responsiveness separately from compilation time.
- Confirm hits, eliminations, incoming damage, sustained low health, and respawn visually as separate events. The final elimination must remain visible before presenting results. Check the whole results card and verify its navigation in real runs; a hittable accessibility node does not prove its visible area is intact.
- Before updating CodePaws Showcase, actually run the public project's candidate in CCD. Inspect native uncropped captures of setup, a normal 10v10 match, an upward sweep through the sky's wrap and zenith, defeat, low health and results. Review recorded movement, including foot placement against deck marks; do not infer animation quality from stills. Record startup and frame pacing, separate simulator from real-device results, and never substitute automated assertions for sight and interaction.
- Publish only original live-match/setup captures or the independently designed app icon. Do not publish controlled QA scenarios or visually adjust pixels inside gameplay screenshots.
- Before switching Showcase URLs, verify each file fits the client's 6 MiB limit, check decoded pixels/orientation after any lossless optimization, and verify the public Git LFS download as well as actual artwork loading in the app.
