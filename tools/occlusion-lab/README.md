# occlusion-lab (experimental)

Compares ways to tell which face regions are covered (by a hat, hair, a hand,
a mask, sunglasses, a mug: anything), so a covered region's blendshapes can be
set to 0 instead of being whatever MediaPipe guesses. The blendshape model only
sees landmarks, and the face mesh fills in covered landmarks, so nothing in
MediaPipe's output says a region is covered; these methods look at the pixels.

Regions: `brow.left`, `brow.right`, `eye.left`, `eye.right`, `mouth` (left and
right are the subject's, as in MediaPipe's landmark sets and blendshape names).
Every method scores each region's visibility from 0 (covered) to 1:

| method | what it measures | needs |
|---|---|---|
| `skin` | fraction of the region the colour of the cheeks (YCrCb median ± spread) | nothing; fails when the cheeks are covered too (masks, scarves) and for hands (skin coloured) |
| `seg` | mean "face skin" confidence from MediaPipe's selfie multiclass segmenter (hair, body skin such as a hand, clothes and accessories are its other classes) | `selfie_multiclass_256x256.tflite` (Apache 2.0, ~16 MB, downloaded at configure time by cmake/FetchMediaPipe.cmake) |
| `ref` | luminance correlation × chroma similarity with the same region in a reference capture of the uncovered face, aligned by an affine fit of the region's landmarks | a reference frame per user (in the app: a calibration step) |

Each runs on the face cropped and scaled to 320×320.

A fourth method, `cons` (self-consistency), runs the landmarker again on the
frame rotated, shifted and zoomed and scores each region by how far its
blendshapes move.

## Findings (2026-11-21)

Recommended, and now in the app (`app/ui/occlusion_detector.h`, core `occlusion.h`, setting `occlusion.detection`): the **gate** (`gate.h` here): the segmenter judges which regions are
covered, with per-region thresholds, and runs only when a region's appearance
has changed since its last judgement (or once a second), at most 5 times a
second. A covered region's blendshapes are set to 0.

- Real coverings (100 photos, 92 covered regions): the segmenter at the gate's
  thresholds catches 87 and marks no visible region covered. The misses are
  headset microphones (blendshapes mostly barely affected), a pen, and a phone
  grazing an eye. Thin objects across the mouth are its weak spot.
- Simulated clips (`--clips`, 276 s): 86/92 covered region-segments caught,
  0.2% of visible region-frames marked covered (0% on expressions, head turns
  and dim light), the segmenter ran 1.26 times a second, and the gate itself
  costs 0.4 ms a frame. The segmenter takes ~68 ms, so in the app it belongs
  on its own thread (about 9% of a core), adding about one run of delay.
- Under real coverings, blendshapes are wrong in most covered regions (46 of
  68; median error 0.26 against the uncovered photo), confirming the problem.
- Self-consistency predicts broken blendshapes well under pasted patches
  (`--sweep`, AUC 0.82) but not under real coverings (region AUC 0.70): the
  landmarker's guesses under a real hat or mask are steady. Small
  perturbations work as well as large ones. The tracker's own frame-to-frame
  wobble (free) reaches AUC 0.84 on simulated clips of real coverings: a
  possible extra trigger, not a judge.
- Rejected: cheek skin colour (fails on hands and when masks cover the
  cheeks), comparison with a reference frame (fires on closed eyes and
  smiles), segmenting a zoomed mouth crop (no gain on pens, double the cost).

`--timing` measures the per-frame costs; `--dump <csv>` writes every image's
blendshapes and method scores.

## Running

```powershell
# GUI: the dataset, any image, or the webcam (start it yourself)
build\tools\occlusion-lab\occlusion-lab.exe --dataset tools\occlusion-lab\dataset

# Benchmark: AUC per method and region, the best threshold, every mistake,
# and an annotated image per sample (photo + labels, then each method's overlay)
build\tools\occlusion-lab\occlusion-lab.exe --bench --dataset tools\occlusion-lab\dataset --annotate out
```

In the GUI, outlines are green (visible) or red (covered) by the chosen
method's threshold, dashed where that disagrees with the label; the overlay
darkens what the chosen method doesn't see as visible. With the camera, press
"Use this frame as the reference" with nothing covering your face before
judging `ref`.

## Coverage sweep

```powershell
# one process per person runs them in parallel; ~10 min for all four
build\tools\occlusion-lab\occlusion-lab.exe --dataset tools\occlusion-lab\dataset --sweep p1.csv --person p1 [--examples dir]
python tools\occlusion-lab\analyze_sweep.py p1.csv p2.csv p3.csv p4.csv
```

Starting from each person's uncovered `clean`, `smile`, `surprised` and
`eyes_closed` images, pastes a rectangle over each region, sliding in from the
top, bottom, image left or image right, 10% of the region at a time, textured
with a real hand (from the person's `hand_mouth`), real fabric (their
`beanie`) or flat grey. Each row records the exact coverage, every method's
score, and how far the region's blendshapes moved from the uncovered image's
values. `analyze_sweep.py` reports blendshape error against coverage, scores
against coverage per texture, how well each method predicts broken blendshapes
(error > 0.15), and which side's blendshapes move under one-sided coverage.

The pasted rectangles are harsher than real objects in one way: they have no
outline or context (a hand without fingers or an arm). The segmenter, which
relies on that context, mostly ignores small skin-coloured or grey patches
inside the face outline, though it catches real hands in the dataset photos.

### Self-consistency

```powershell
occlusion-lab.exe --dataset tools\occlusion-lab\dataset --sweep p1.csv --consistency p1_c.csv --no-methods --person p1
python tools\occlusion-lab\analyze_consistency.py --cons p1_c.csv ... [--methods <sweep CSVs with method scores>]
```

Instead of asking whether a region is covered, asks whether each blendshape is
trustworthy: the landmarker runs again on the frame mirrored, rotated ±5°,
shifted 3% and zoomed 8%, and a blendshape that moves a lot between them is
suspect (a visible region is read from the pixels and stays put; a covered one
is guessed, and the guess wanders). `--consistency` writes one row per region
blendshape per covered image with its true error and each perturbation's
change; the analysis reports how well each signal predicts broken blendshapes
(error > 0.15) and flips across 0.5 (false or missed fires), next to the
coverage itself and the occlusion methods.

## Dataset

`dataset/<person>/<name>.jpg`, labelled by name in `dataset/labels.json`
(`{"covered": [...], "unsure": [...]}`; unsure regions aren't scored). Each
person's `clean.jpg` is the `ref` method's reference and is not scored by it.
The images are AI-generated (Codex image generation): a clean webcam-style
photo of four made-up people, then edits of it, so each set keeps the same
face, pose and lighting. They're 960×720 JPEGs.
