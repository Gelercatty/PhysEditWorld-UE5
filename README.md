<p align="center">
  <a href="https://yizhiqianbi.github.io/physeditworld/"><img src="assets/physeditworld.svg" width="100%" alt="PhysEditWorld — the same jump at normal and half gravity in Unreal Engine 5"></a>
</p>

<div align="center">

**A Large-Scale Dataset Toward Physics-Editable World Models**

<p>
  <a href="https://yizhiqianbi.github.io/physeditworld/"><strong>Project&nbsp;Page</strong></a> &nbsp;·&nbsp;
  <a href="https://arxiv.org/abs/2606.26694"><strong>Paper</strong></a> &nbsp;·&nbsp;
  <a href="https://www.modelscope.cn/datasets/GelerCAT/PhysicalWorld"><strong>Dataset</strong></a> &nbsp; &nbsp;
  <a href="#quick-start"><strong>Quick&nbsp;Start</strong></a> &nbsp;·&nbsp;
  <a href="https://github.com/Gelercatty/PhysEditWorld-UE5/releases/tag/v0.1.0"><strong>Release&nbsp;v0.1.0</strong></a>
</p>

</div>

<p align="center">
  <a href="#dataset">
    <picture>
      <source media="(max-width: 720px)" srcset="assets/project-stats-mobile.svg">
      <img src="assets/project-stats.svg" width="100%" alt="60M+ rendered frames · 100+ hours of gameplay · 12 UE5 scenes · 10 gravity settings">
    </picture>
  </a>
</p>

Record a player’s actions once and replay them under different gravity settings. PhysEditWorld keeps the scene, starting pose, controller and camera policy fixed so you can measure how the motion changes.

## News

- **Dec 20, 2026** · [**UE 5.7 Editor plugin v0.1.0**](https://github.com/Gelercatty/PhysEditWorld-UE5/releases/tag/v0.1.0) is out with recording, replay and a [60 Hz example](Examples/ThirdPerson/README.md).
- **Jun 25, 2026** · We posted the [PhysEditWorld paper](https://arxiv.org/abs/2606.26694) on arXiv.

## Quick Start

**[Source ZIP](https://github.com/Gelercatty/PhysEditWorld-UE5/releases/download/v0.1.0/PhysEditWorld-UE5-0.1.0-source.zip)** &nbsp;·&nbsp; [Install](Plugins/PhysEditWorld/README.md) &nbsp;·&nbsp; [Verify setup](Plugins/PhysEditWorld/README.md#verify-the-installation)

### 1. Build on Windows

Use **Unreal Engine 5.7** with the Windows C++ toolchain and SDK. Create a **Third Person** Blueprint project with **Variant** set to **None**, then close the editor. Extract the ZIP, open PowerShell in the folder containing `Tools`, and adjust both paths.

```powershell
$ue = 'C:\Program Files\Epic Games\UE_5.7'
$project = 'C:\Projects\JumpTest\JumpTest.uproject'
.\Tools\BuildPlugin.ps1 -Engine $ue -Project $project
```

### 2. Record and replay

Open the project and choose **Window → PhysEditWorld**. If the entry is missing, enable the plugin under **Edit → Plugins** and restart.

1. Click **Record**. Move with <kbd>W</kbd> <kbd>A</kbd> <kbd>S</kbd> <kbd>D</kbd> and jump with <kbd>Space</kbd>.
2. Press <kbd>T</kbd> to save or <kbd>Esc</kbd> to discard the take.
3. Click **Replay Latest** to watch the recording or **Open Recordings** to find its CSV.

Quick Start runs in a temporary play window. Your level and Blueprints stay unchanged.

### 3. Compare gravity

[Run the matched jump example](Examples/ThirdPerson/README.md) to reproduce the curves in the banner. The same movement and jump inputs produced these measurements in the UE 5.7.4 template.

| Gravity | Jump height | Time airborne | Forward travel |
| :-- | --: | --: | --: |
| 1.0 g | 127.53 cm | 1.02 s | 317.38 cm |
| 0.5 g | 255.10 cm | 2.03 s | 317.38 cm |

The example writes trajectories and a JSON comparison. To test your own input, [replay a saved take](Plugins/PhysEditWorld/README.md#replay-a-saved-take).

## Dataset

The [paper](https://arxiv.org/abs/2606.26694) describes the full 12-scene dataset, which pairs multi-view RGB, depth, normals and audio with actions, camera trajectories, engine states, semantic annotations and gravity labels.

The [public release on ModelScope](https://modelscope.cn/datasets/GelerCAT/PhysicalWorld/files?Revision=0917-camera-fix) covers 8 scenes and 10 gravity settings. It includes 6,560 rollouts, each with 8 synchronized RGB views and matching frame and event metadata.

<a href="https://www.modelscope.cn/datasets/GelerCAT/PhysicalWorld"><img src="https://img.shields.io/badge/dynamic/json?url=https%3A%2F%2Fmodelscope.cn%2Fopenapi%2Fv1%2Fdatasets%2FGelerCAT%2FPhysicalWorld&amp;query=%24.data.downloads&amp;label=ModelScope+downloads&amp;style=for-the-badge&amp;color=0f766e&amp;labelColor=111e3a&amp;cacheSeconds=3600" width="230" alt="Downloads reported by ModelScope"></a>

<sub>ModelScope’s <a href="https://github.com/modelscope/modelscope_hub/releases/tag/v0.7.2">download count</a> can include partial and repeated downloads. It does not measure unique users.</sub>

[![PhysEditWorld scenes, matched replays, camera trajectories and synchronized modalities](assets/physeditworld-overview.webp)](https://yizhiqianbi.github.io/physeditworld/)

## Release status

- [x] [Dataset](https://www.modelscope.cn/datasets/GelerCAT/PhysicalWorld) and [paper](https://arxiv.org/abs/2606.26694)
- [x] [Editor plugin source](Plugins/PhysEditWorld/README.md) and [trajectory example](Examples/ThirdPerson/README.md)
- [ ] Linux batch tools for replay, rendering and encoding
- [ ] Rendered Third Person rollouts at both gravity settings

Tested on **UE 5.7.4 Win64 Editor**. The [multi-camera integration](Plugins/PhysEditWorld/README.md#movie-render-graph-integration) requires a project-specific graph and rig. Packaged games and Linux builds remain unverified.

## Authors

<p>
  Bin&nbsp;Hu<sup>*</sup>, Yanwen&nbsp;Ma<sup>*</sup>, Jiehui&nbsp;Huang, Ziliang&nbsp;Zhang, Haoning&nbsp;Wu, Ruicheng&nbsp;Zhang, Yaokun&nbsp;Li, Zijun&nbsp;Wang, Yuechen&nbsp;Zhang, Chun-Mei&nbsp;Tseng, Hanhui&nbsp;Li, Shengju&nbsp;Qian, Jun&nbsp;Zhou, Kaipeng&nbsp;Zhang, Xiaodan&nbsp;Liang, Jiaya&nbsp;Jia, Xiu&nbsp;Li
  <br>
  <sub>* Equal contribution</sub>
</p>

## Citation

<details>
<summary>BibTeX</summary>

```bibtex
@misc{hu2026physeditworldlargescaledatasetphysicseditable,
  title         = {PhysEditWorld: A Large-Scale Dataset Toward Physics-Editable World Models},
  author        = {Bin Hu and Yanwen Ma and Jiehui Huang and Ziliang Zhang and
                   Haoning Wu and Ruicheng Zhang and Yaokun Li and Zijun Wang and
                   Yuechen Zhang and Chun-Mei Tseng and Hanhui Li and Shengju Qian and
                   Jun Zhou and Kaipeng Zhang and Xiaodan Liang and Jiaya Jia and Xiu Li},
  year          = {2026},
  eprint        = {2606.26694},
  archivePrefix = {arXiv},
  primaryClass  = {cs.CV},
  url           = {https://arxiv.org/abs/2606.26694}
}
```

</details>
