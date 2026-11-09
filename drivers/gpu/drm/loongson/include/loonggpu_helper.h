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

/*
 * fix case 24
 */
static inline void lg_ttm_validate_buffer_set_shared(struct ttm_validate_buffer *valid_buf, unsigned int num_shared)
{
	valid_buf->num_shared = num_shared;
}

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

static inline int lg_drm_sched_init(struct loonggpu_ring *ring,
				const struct drm_sched_backend_ops *ops,
				unsigned num_hw_submission,
				unsigned hang_limit,
				long timeout, struct loonggpu_device *adev)
{
	const struct drm_sched_init_args args = {
		.ops = ops,
		.submit_wq = NULL,
		.num_rqs = DRM_SCHED_PRIORITY_COUNT,
		.credit_limit = num_hw_submission,
		.hang_limit = hang_limit,
		.timeout = timeout,
		.timeout_wq = NULL,
		.score = NULL,
		.name = ring->name,
		.dev = adev->dev,
	};
	return drm_sched_init(&ring->sched, &args);
}

static inline int lg_drm_irq_install(struct drm_device *ddev, struct pci_dev *pdev,
					int *irq, int vec, irq_handler_t handler)
{
	int r;
	r = pci_irq_vector(pdev, vec);
	if (r < 0)
		return r;
	*irq = r;
	/* PCI devices require shared interrupts. */
	r = request_irq(*irq, handler, IRQF_SHARED,
			ddev->driver->name, ddev);
	return r;
}


static inline void lg_drm_irq_uninstall(struct drm_device *ddev, int irq)
{
	free_irq(irq, ddev);
}

static inline int lg_ttm_populate_and_map_pages(struct loonggpu_device *adev,
						struct ttm_tt *ttm,
						struct ttm_operation_ctx *ctx)
{
	int ret, i;

	ret = ttm_pool_alloc(&adev->mman.bdev.pool, ttm, ctx);
	if (ret)
		return ret;

	for (i = 0; i < ttm->num_pages; ++i)
		ttm->pages[i]->mapping = adev->mman.bdev.dev_mapping;
	return 0;
}

static inline void lg_ttm_unmap_and_unpopulate_pages(struct loonggpu_device *adev,
						struct ttm_tt *ttm)
{
	int i = 0;

	for (i = 0; i < ttm->num_pages; ++i)
		ttm->pages[i]->mapping = NULL;

	ttm_pool_free(&adev->mman.bdev.pool, ttm);
}

static bool loonggpu_drm_sched_dependency_optimized(struct dma_fence* fence,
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

static inline bool lg_drm_sched_dependency_optimized(struct dma_fence *fence,
						struct drm_sched_entity *s_entity)
{
	return loonggpu_drm_sched_dependency_optimized(fence, s_entity);
}

static inline int lg_pwm_apply_state(struct pwm_device *pwm,
				     struct pwm_state *state)
{
	return pwm_apply_might_sleep(pwm, state);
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

static inline bool lg_ring_sched_thread_avai(struct loonggpu_ring *ring)
{
	if (!ring)
		return false;
	if (!drm_sched_wqueue_ready(&ring->sched))
		return false;
	return true;
}

static inline int lg_ttm_bo_wait(struct ttm_buffer_object *tbo,
				bool interruptible, bool no_wait)
{
	struct ttm_operation_ctx ctx2 = { interruptible, no_wait };
	return ttm_bo_wait_ctx(tbo, &ctx2);
}

static inline const struct edid *lg_drm_do_get_edid(struct drm_connector *connector,
					int (*get_edid_block)(void *data, u8 *buf,
							      unsigned int block, size_t len),
					void *context)
{
	const struct drm_edid *edid;
	edid = drm_edid_read_custom(connector, get_edid_block, context);
	return drm_edid_raw(edid);
}

static inline struct dma_fence_array *lg_dma_fence_array_create(int num_fences,
						struct dma_fence **fences,
						u64 context, unsigned int seqno,
						bool signal_on_any)
{
	struct dma_fence_array *array;

	array = dma_fence_array_create(num_fences, fences, context, seqno);

	if (!array)
		return NULL;
	/* HACK: emulate removed signal_on_any by poking num_pending. */
	if (signal_on_any)
		atomic_set(&array->num_pending, 1);

	return array;
}

#endif /* __LOONGGPU_HELPER_H__ */
