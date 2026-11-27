// The camera, as far as the hotel has one: its prices (Arcturus's RequestCameraConfigurationEvent), and taking a picture or a room's
// thumbnail, which needs Arcturus's camera server, and acc_camera: the user is told whichever they lack. Publishing needs a picture
// taken, so it never has one to publish and goes unanswered, as Arcturus's.
#pragma once

namespace hotel {

struct Hotel;
struct Connection;
class Reader;

// CameraPrices: camera.price.credits and camera.price.points for a picture, camera.price.points.publish to publish one.
bool on_camera_configuration(Hotel& h, Connection& c, Reader& r);

// [float zoom][the room, deflated]: CameraRoomPictureEvent, and CameraRoomThumbnailEvent alike.
bool on_camera_render(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel
