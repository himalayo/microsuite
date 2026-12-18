#include "hotel/pets/pets.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"

namespace hotel {

void route_pets(Router& router) {
    namespace in = packets::in;
    router.add(in::PETS_INVENTORY, on_pets_inventory);
    router.add(in::PET_PLACE, on_place_pet);
    router.add(in::PET_PICKUP, on_pickup_pet);
    router.add(in::PET_MOVE, on_move_pet);
    router.add(in::PET_INFO, on_pet_info);
    router.add(in::PET_TRAINING_PANEL, on_pet_training_panel);
    router.add(in::PET_RESPECT, on_respect_pet);
    router.add(in::PET_PALETTES, on_pet_palettes);
    router.limit(in::PET_PALETTES, 500);  // Arcturus's RequestPetBreedsEvent.getRatelimit
    router.add(in::PET_NAME_CHECK, on_check_pet_name);
    router.add(in::PET_USE_PRODUCT, on_use_pet_product);
    router.add(in::PET_RIDE_SETTINGS, on_pet_ride_settings);
    router.add(in::PET_RIDE, on_pet_ride);
    router.add(in::PET_REMOVE_SADDLE, on_remove_saddle);
    router.add(in::PET_TOGGLE_BREEDING, on_toggle_plant_breeding);
    router.add(in::PET_BREED, on_breed_plants);
    router.add(in::PET_COMPOST, on_compost_plant);
    router.add(in::PET_PACKAGE_OPEN, on_open_pet_package);
    router.add(in::PET_BREEDING_CONFIRM, on_confirm_pet_breeding);
    router.add(in::PET_BREEDING_CANCEL, on_cancel_pet_breeding);
}

}  // namespace hotel
