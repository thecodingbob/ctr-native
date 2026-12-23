#include <shared/ctr_test.h>
#include "../game/CollHitbox.h"

int main(void)
{
	struct InstDef crates[2] = {0};
	struct BSP box = {0};
	box.flag = (BSP_HITBOX_CLASS_TOUCH << 8) | BSP_HITBOX_COLLIDABLE | BSP_HITBOX_USE_Y_AXIS;
	box.data.hitbox.instDef = &crates[0];
	struct BSP copy = box;
	CTR_TEST_CHECK(Coll_SameHitbox(&box, &copy), "same pickup copied into another leaf");
	copy.data.hitbox.instDef = &crates[1];
	CTR_TEST_CHECK(!Coll_SameHitbox(&box, &copy), "distinct pickups at the same position");
	copy = box;
	copy.data.hitbox.center.x++;
	CTR_TEST_CHECK(!Coll_SameHitbox(&box, &copy), "distinct shapes on one instance");
	box.flag = BSP_HITBOX_COLLIDABLE;
	copy = box;
	CTR_TEST_CHECK(!Coll_SameHitbox(&box, &copy), "separate solid hitboxes");
	CTR_TEST_CHECK(Coll_SameHitbox(&box, &box), "same solid hitbox");
	return CtrTest_Summary();
}
