# Korean runtime: exact reward / score / confirmation copy owners (Dec 26)

Derived from authorized retail i386 executable SHA256
`68ceb386829066f8455b9d027320af962584321f3e2e8a79c72841495a6134c3`
and the English table SHA256
`9a7943e0a40234112994811c667ed9a361c00227900b0c3da57d87739117c059`.
No game data or executable is shipped.

## Reward producer
Native 0x49b0d5 reward-success calls 0x499890 and selects state 0x24
through 0x43f8c0. 0x498010 local phase at 0x67ee50 must be 2;
selection 0x67ee4c must be 0..8. The 72-byte table at 0x5c1e88/94
contains pairs of exact IDs 947–962 (missing second entries are -1),
Y=260/310. 0x498100/152 resolver -> 0x49810b/15d copied object -> 
0x498117/169 draws the same stack object. 0x48eee0 sets the exact
rect (-640,0,1280,480), 0x48f3c0 uses pixel-wrap branch 0x48f0b0,
0x48eb60 populates 16×128 byte lines. Source-owned output at 0x48f18c
uses ESI object, EDI slot and EBX row; caller parent return is ESP+48.
Flags 0x104, font 3, scale 1, priority 9, x=320, line step=30.
Reward current state is expressly NOT gameplay presentation, so the
new RewardTheater uses existing theater rectangle; only proven
reward source may produce translated text there. 2D routes use their
matching existing opt-in.

Literal rows are split by LF (no token mapping). Every original scratch
line must match complete source-derived native lines, and all translated
lines must fit the current display and native rectangle, with equal
numbers of nonempty lines. Source table pointer, object lifecycle,
exact parent, width, glyphs, queue and clip validation precede suppression.
Native strings and scratch are never overwritten. No translation is
provided for an unknown wrapper or for a changed source layout.
The generic length/character wrapping path 0x48f040 remains stock.

## Score and confirmation
ID1067 no-score label has seven native copied producers with five
specific draw roles (object offsets 271e4,27144,27288,273c8,271e8).
Single-line and verified one-row pixel wrap are admitted only in existing
front-end presentations, not the pause or world-marker context.
IDs 497/498 use exact alternate 0x48f280 writer in native Window
yes/no button roles. Post-copy 0x48f2af uses ESP+8 caller, +12 object,
+16 source. Same constructor/reset/destructor/escaped-address fences
as previous buttons apply. Cross role, unrecognized caller, arbitrary
copied/player text, missing/changed source and unsupported state all
remain stock.

## Exclusions
No VR racing ESC widening or shared world rank/rival anchor change.
No generic recovery for dynamic formats, names or other text objects.
No image/DDS or model changes. Native Windows fixture/build/packaging
tests verify the code; actual PC/Quest gameplay remains untested.
