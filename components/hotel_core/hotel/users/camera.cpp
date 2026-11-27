#include "hotel/users/camera.hpp"

#include <cstdint>

#include "hotel/common/settings.hpp"
#include "hotel/hotel.hpp"
#include "hotel/moderation/moderation.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"

namespace hotel {

namespace {

// Arcturus's CameraPriceComposer.
class CameraPricesComposer : public Composer {
public:
    CameraPricesComposer(int32_t credits, int32_t points, int32_t publish_points)
        : Composer(packets::out::CAMERA_PRICES), credits_(credits), points_(points), publish_(publish_points) {}
protected:
    void body(Writer& w) const override { w.i32(credits_).i32(points_).i32(publish_); }
private:
    int32_t credits_, points_, publish_;
};

}  // namespace

bool on_camera_configuration(Hotel& h, Connection& c, Reader&) {
    with_settings(h, *c.user, {"camera.price.credits", "camera.price.points", "camera.price.points.publish"},
                  [](Hotel&, User& u, const Settings& s) {
                      send_to(u, CameraPricesComposer{s.i32("camera.price.credits", 2), s.i32("camera.price.points", 0),
                                                      s.i32("camera.price.points.publish", 10)});
                  });
    return true;
}

// Arcturus's CameraRoomPictureEvent and CameraRoomThumbnailEvent: without acc_camera, an alert saying so; with it, the picture goes
// to Arcturus's camera server, which this hotel has none of, so the alert that the camera is off.
bool on_camera_render(Hotel& h, Connection& c, Reader&) {
    const bool allowed = c.user->rank().camera == Access::Yes;
    const std::string key = allowed ? "camera.disabled" : "camera.permission";
    with_texts(h, *c.user, {key}, [allowed, key](Hotel&, User& u, const Settings& t) {
        alert(u, std::string(t.str(key, allowed ? "Sorry! Camera is disabled :(" : "You don't have permission to use the camera!")));
    });
    return true;
}

}  // namespace hotel
