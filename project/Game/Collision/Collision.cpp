#include "Collision.h"
#include "../../Scene/LevelLoader.h"

bool Collision::TryGetGroundHeight(const std::vector<LevelColliderData>* floors,
    float x, float z, float& groundY) {
    if (!floors) {
        return false;
    }

    bool found = false;
    for (const LevelColliderData& floor : *floors) {
        if (!floor.hasCollider || floor.type != "BOX") {
            continue;
        }

        // XZ座標が床の範囲に入るか調べる。床の端も範囲に含める。
        const float halfX = floor.size.x * 0.5f;
        const float halfZ = floor.size.z * 0.5f;
        if (x < floor.center.x - halfX || x > floor.center.x + halfX ||
            z < floor.center.z - halfZ || z > floor.center.z + halfZ) {
            continue;
        }

        // 床が重なっている場合は、最も高い上面を使う。
        const float topY = floor.center.y + floor.size.y * 0.5f;
        if (!found || topY > groundY) {
            groundY = topY;
            found = true;
        }
    }
    return found;
}
