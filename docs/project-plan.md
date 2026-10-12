# Project Plan — Milkdrop-style music visualizer with a custom rasterizer

SIN5014 – Fundamentals of Graphics Processing · Matheus Rocha (undergraduate, USP no. 11885102) · Oct 6 → Nov 24, 2026

---

## 1. Goal

Build a **real-time animation generated from a piece of music**, in the style of Milkdrop (Winamp), without OpenGL or a ready-made engine.

![](imagens/milkdrop-1.png){height=3.2cm} ![](imagens/milkdrop-2.png){height=3.2cm} ![](imagens/milkdrop-3.png){height=3.2cm}

References: <https://en.wikipedia.org/wiki/MilkDrop> · <https://www.geisswerks.com/milkdrop/>

---

## 2. Requirements

1. Implement a custom 3D visualization pipeline that draws into a framebuffer.
2. Extract features from the audio (beats/BPM, for example) and use them to animate the scene.
3. Apply image-processing effects to the previous frame (feedback with zoom and rotation, blur, decay) to reach the Milkdrop look.
4. Display the result in a window/GUI or as PNG/video.
5. Rasterizer, pipeline and effects without external libraries.
6. Real time, combining audio, 3D and image processing.
7. The animation visibly reacts to the music: a beat changes the scene in under 1s.

---

## 3. Planned deliverables

| Milestone | Date | Deliverable | Requirement | Course concepts |
|---|---|---|---|---|
| **Proposal** | **Oct 6** | Proposal presentation | Idea, techniques, scope and schedule presented | — |
| **Graphics base** | Oct 20 | Spinning 3D cube with filled faces and correct z-buffer | Output working; matrix and rasterization tests passing | Geometry and coordinates; viewing pipeline; line drawing and polygon filling; data structures |
| **Midterm** | **Nov 3** | The music drives the animation (partial result) | A music file plays and the scene reacts to bands and beats; progress slides ready | — |
| **Milkdrop effect** | Nov 17 | Feedback, blur, palettes and presets | The visuals look like Milkdrop | Enhancement and smoothing; color and lighting models |
| **Final** | **Nov 24** | Source code and final presentation | All requirements met | — |
