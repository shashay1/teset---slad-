SLADTouch 0.2.3 - cloud build (no Visual Studio needed)

Contains: AE 1.6.1130 support + Squirt FX (mod event SquirtFX_Squirt) on top of the original source.

1. Make a free account on github.com, click "+" > "New repository", name it anything, choose PRIVATE, Create.
2. On the empty repo page click "uploading an existing file". Drag in everything from this folder
   (the .github folder, the cpp folder, this file) - drag the folders themselves, not the zip. Click "Commit changes".
3. Open the "Actions" tab. Click "Build SLADTouch.dll" on the left, then "Run workflow" > "Run workflow".
   If GitHub asks you to enable workflows, enable them.
4. Wait 20-40 minutes (the first run builds all libraries). Click the finished run (green tick).
   At the bottom, under "Artifacts", download "SLADTouch-dll". Unzip it: SLADTouch.dll.
5. In MO2, right-click the "SLAD Touch 1.6.1130 fix" mod > Open in Explorer > SKSE\Plugins,
   replace SLADTouch.dll with the new one. Check the SKSE log for "SexLab Alpha Touching 0.2.3".

If the run fails (red cross), open it, click the failed step and send me the last ~40 lines of its log.
