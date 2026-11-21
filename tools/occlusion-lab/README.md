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
| `seg` | mean "face skin" confidence from MediaPipe's selfie multiclass segmenter (hair, body skin such as a hand, clothes and accessories are its other classes) | `selfie_multiclass_256x256.tflite` (Apache 2.0, ~16 MB, downloaded at configure time) |
| `ref` | luminance correlation × chroma similarity with the same region in a reference capture of the uncovered face, aligned by an affine fit of the region's landmarks | a reference frame per user (in the app: a calibration step) |

Each runs on the face cropped and scaled to 320×320.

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

## Dataset

`dataset/<person>/<name>.jpg`, labelled by name in `dataset/labels.json`
(`{"covered": [...], "unsure": [...]}`; unsure regions aren't scored). Each
person's `clean.jpg` is the `ref` method's reference and is not scored by it.
The images are AI-generated (Codex image generation): a clean webcam-style
photo of four made-up people, then edits of it, so each set keeps the same
face, pose and lighting. They're 960×720 JPEGs.
