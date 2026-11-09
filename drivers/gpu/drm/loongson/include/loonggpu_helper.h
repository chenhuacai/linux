#ifndef __LOONGGPU_HELPER_H__
#define __LOONGGPU_HELPER_H__

#include <linux/aperture.h>
#include <linux/console.h>
#include <linux/dma-buf.h>
#include <linux/dma-mapping.h>
#include <linux/mmu_context.h>
#include <linux/kthread.h>
#include <linux/cpufreq.h>
#include <linux/dma-fence-array.h>
#include <linux/pwm.h>
#include <linux/vgaarb.h>
#include <drm/drm_bridge.h>
#include <drm/drm_cache.h>
#include <drm/drm_drv.h>
#include <drm/drm_file.h>
#include <drm/drm_modeset_helper.h>
#include <drm/drm_probe_helper.h>
#include <drm/drm_syncobj.h>
#include <drm/drm_vblank.h>
#include <drm/gpu_scheduler.h>
#include <drm/clients/drm_fbdev_helper.h>
#include <drm/ttm/ttm_bo.h>
#include "loonggpu.h"
#include "loonggpu_drm.h"

extern int turn_on_lvds(void);

extern int turn_off_lvds(void);

static inline void lg_turn_on_lvds(void)
{
#if 0
	turn_on_lvds();
#endif
}

static inline void lg_turn_off_lvds(void)
{
#if 0
	turn_off_lvds();
#endif
}

static inline bool loonggpu_drm_sched_dependency_optimized(struct dma_fence* fence,
					struct drm_sched_entity *entity)
{
	struct drm_gpu_scheduler *sched = entity->rq->sched;
	struct drm_sched_fence *s_fence;

	if (!fence || dma_fence_is_signaled(fence))
		return false;
	if (fence->context == entity->fence_context)
		return true;
	s_fence = to_drm_sched_fence(fence);
	if (s_fence && s_fence->sched == sched)
		return true;

	return false;
}

static struct pwm_lookup loongson_pwm_lookup;

static void init_loongson_pwm_lookup(int pwm_id, const char *dev_name)
{
	char provider[20];

	sprintf(provider, "LOON0006:0%d", pwm_id);

	loongson_pwm_lookup.provider = provider;
	loongson_pwm_lookup.index = 0;
	loongson_pwm_lookup.dev_id = dev_name;
	loongson_pwm_lookup.con_id = NULL;
	loongson_pwm_lookup.period = 0;
	loongson_pwm_lookup.polarity = PWM_POLARITY_NORMAL;
	loongson_pwm_lookup.module = "pwm-loongson";
}

static inline void lg_pwm_add_table(struct pwm_lookup *table, size_t num)
{
	pwm_add_table(table, num);
}

static inline void lg_pwm_remove_table(void)
{
	/* make sure pwm_lookup structure is valid */
	if (loongson_pwm_lookup.provider) {
		pwm_remove_table(&loongson_pwm_lookup, 1);
		/* clear pwm_lookup structure after remove it */
		memset(&loongson_pwm_lookup, 0, sizeof(struct pwm_lookup));
	}
}

static inline struct pwm_device *lg_pwm_request(struct device *dev,
						const char *pwm_name,
						int pwm, const char *lable)
{
	init_loongson_pwm_lookup(pwm, dev_name(dev));
	lg_pwm_add_table(&loongson_pwm_lookup, 1);
	return pwm_get(dev, NULL);
}

static inline int lg_pwm_apply_state(struct pwm_device *pwm,
				     struct pwm_state *state)
{
	return pwm_apply_might_sleep(pwm, state);
}

#endif /* __LOONGGPU_HELPER_H__ */
