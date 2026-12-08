# English Switch menu references

The coordinates and colour thresholds use the 1280 × 720 grid defined in
`switch_menu_regions.py`. Each JSON record identifies the source video, time in
seconds, SHA-256 of the unregistered PNG, and measured outer-border registration.
The mask field holds one byte per ROI pixel in row-major order, compressed with zlib
and hex-encoded. The original fixed reference uses an empty registration object.

The system menu has two calibration and two reserved captures from each recording.
Screen Settings uses two calibration and four reserved captures from the common
English collection menu. Both labels describe the collection shell. Repeated
captures within one video share an author and a recording. Each of the six regions
also has one fixed anchor. The second pair at 65.72 and 66.82 seconds was reserved before the edge correction. The original reserved pair is also checked.

Sources are [English collection gameplay](https://www.youtube.com/watch?v=S26lUv598_o)
and [the second Switch recording](https://www.youtube.com/watch?v=dv9axuULtdA).

The frozen release baseline comes from [run 47316306613](https://github.com/JC6/BattleCity/actions/runs/47316306613).
It contains six binary region masks and four lossless RGB control patches per display
and repeat. The manifest records the revision, artifact digests, original PNG
digests and SHA-256 of each distinct crop. CI only downloads the run being tested.
To reproduce the fixture from the digest-verified original artifacts and the GitHub
artifact-list response, run `python3 tests/nes/switch_menu_acceptance.py EXTRACTED ARTIFACTS.json release-baseline.json`.

For the two picture badges, we tested each combination of −1, 0 and +1 grid pixel
for horizontal offset, vertical offset, width and height (81 candidates). We
resampled each 36 × 36 badge mask about its top-left corner using nearest
neighbours and left adjacent text in place. The two calibration frames selected
a one-pixel upward offset and a one-pixel increase in height. The table gives the
median IoU across the anchor and four reserved frames. Repeat variation was zero
in all four groups. The delivered geometry is retained because both 720p groups
lost overlap. These are offline mask predictions from
[run 47964022302](https://github.com/JC6/BattleCity/actions/runs/47964022302).

| Display | Delivered | Candidate |
| --- | ---: | ---: |
| Web 720p | 87.33% | 85.37% |
| Android TV 720p | 87.33% | 85.37% |
| Web 1080p | 84.79% | 85.06% |
| Android TV 1080p | 84.73% | 84.90% |
