// The floor plan editor's questions about the user's room (Arcturus's floorplaneditor events): which tiles furniture stands on, and
// where the door is; and saving a plan, which needs acc_floorplan_editor.
//
// Not here: saving a plan for those who may (Arcturus's custom layouts); they are told nothing.
#pragma once

namespace hotel {

struct Hotel;
struct Connection;
class Reader;

// OccupiedTiles: the map tiles under the floor items (FloorPlanEditorBlockedTilesComposer), each once; an item whose own tile is
// already among them adds none.
bool on_occupied_tiles(Hotel& h, Connection& c, Reader& r);

// RoomEntryTile: the door's tile and direction (FloorPlanEditorDoorSettingsComposer). Arcturus follows it with its
// RoomFloorThicknessUpdatedComposer, whose header Nitro does not know.
bool on_room_entry_tile(Hotel& h, Connection& c, Reader& r);

// [string map][int32 door x, y, direction][int32 wall thickness, floor thickness, wall height]: Arcturus's FloorPlanEditorSaveEvent.
// Without acc_floorplan_editor, an alert (texts' floorplan.permission).
bool on_save_floor_plan(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel
