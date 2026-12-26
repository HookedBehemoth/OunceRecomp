# gsys: water volumes and the water surface

*Water volumes* are boxes of water that a pass draws into small pictures, so that other shaders know what lies under the
surface. The *surface simulation* is a small ripple picture that moves with the camera.

- **The index of a volume** is its place in the pool: actor items 0..63, model items 0x40 + (0..31). A fresh pool hands
  out the last place first, and a freed one is used first.
- **Which volumes draw.** A model volume needs the view's bit in both of the model's view words, then its sphere test.
  Hyrule Field draws 2 of its 14.
- **The simulation runs for 3 seconds after the last disturbance,** and on every frame that is not paused, because
  `UpdateWaterSurface` sets the flag when its step is not 0. A disturbance is an effect of group 0x10000 ("countup")
  drawn into the ripple picture.
- Who writes the ripple lists is not known; they are zero in Hyrule Field.
