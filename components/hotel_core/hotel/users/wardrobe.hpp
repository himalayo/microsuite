// The wardrobe's saved outfits (inventory::WardrobeComponent): showing them, and saving one.
#pragma once

namespace hotel {

struct Hotel;

struct Connection;
class Reader;

// UserWardrobe: the outfits, as Arcturus's RequestUserWardrobeEvent sends them.
bool on_request_wardrobe(Hotel& h, Connection& c, Reader& r);
// SaveWardrobeEvent: [int32 slot][str look][str gender]. Nothing is sent back.
bool on_save_wardrobe(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel
