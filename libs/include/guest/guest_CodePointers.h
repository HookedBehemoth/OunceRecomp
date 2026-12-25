#pragma once

namespace guest {

/// The image, once it lies in its memory at boot: every relocated word that holds a function's address becomes the host
/// function's pointer (the lifted BLR and BR call what they find), and every one that holds an address of the image is moved
/// to where the image lies. Ends the process when the image is not the one that was lifted
void RelocateImage();

}  // namespace guest
