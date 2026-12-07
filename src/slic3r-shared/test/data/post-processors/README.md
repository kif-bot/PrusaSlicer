G-code post-processor plugin bundles of the slic3r-shared tests (`GCodePostProcessorTests.cpp`).

- `org.test.postprocessors`: post-processors of the API version 1.0.0.
- `org.test.future`: requires the API version 2.0.0, its post-processor is not loaded.
- `org.test.postprocessors/empty.txt`: an empty file; it must not keep the bundle from loading.
