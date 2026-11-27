# Tide Relay production standard

- Work and submit directly on `main`; do not create review or feature branches. Verify the actual project before pushing.

- The visual target is detailed, realistic high-definition 3D: believable materials and light, rounded hard-surface characters, and a legible industrial setting. Voxel, pixel-art, and box-only placeholder scenes do not meet this target. All geometry, materials, iconography, and equipment must be original; no third-party shooter assets or exact map recreations.
- The start control must respond to the first tap, promptly show visible feedback, and either present a working match or provide a clear error and retry. Treat responsiveness separately from compilation time.
- Confirm eliminations visually: the struck unit must react, power down and fall, with a distinct hit marker and score feedback. Elimination, respawn, and team scoring are separate events.
- Before updating CodePaws Showcase, actually run the public project's candidate in CCD, inspect uncropped runtime captures of the menu, a 10v10 match and a confirmed elimination, and record startup and frame pacing measured on the test device. Report simulator and real-device results separately. Automated rule tests do not replace this check.
