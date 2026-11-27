// The recycler (Arcturus's RequestRecylerLogicEvent and RecycleEvent): the prizes it may give, by rarity (catalog:recycler, from
// recycler_prizes, with the settings' hotel.ecotron.rarity.chance.<rarity>), and recycling: recycler.value items or more of the user's
// inventory, every one of them recyclable, for one prize.
//
// Not here: the prize box itself (Arcturus's handleRecycle, an ecotron_box holding the prize, and opening it). Recycling that would
// give one is refused as Arcturus refuses one with no prize to give: an AlertPurchaseFailed, and the items are kept. (Arcturus's,
// with no prizes as in the base data, has already taken the items when it finds none, and gives nothing.)
#pragma once

namespace hotel {

struct Hotel;
struct Connection;
class Reader;

// RecyclerLogic (Arcturus's RecyclerLogicComposer): each rarity with prizes, its chance, and its prizes.
bool on_recycler_prizes(Hotel& h, Connection& c, Reader& r);

// [int32 count][int32 item id]*count: fewer than recycler.value, or an id not in the inventory, does nothing; otherwise
// AlertPurchaseFailed (SERVER_ERROR), as Arcturus's for an item not recyclable or given twice, and here for every other (see above).
bool on_recycle(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel
