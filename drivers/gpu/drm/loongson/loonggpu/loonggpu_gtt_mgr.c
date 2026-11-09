#include "loonggpu.h"

static inline struct loonggpu_gtt_mgr *
to_gtt_mgr(struct ttm_resource_manager *man)
{
	return container_of(man, struct loonggpu_gtt_mgr, manager);
}

/**
 * loonggpu_gtt_mgr_init - init GTT manager and DRM MM
 *
 * @man: TTM memory type manager
 * @p_size: maximum size of GTT
 *
 * Allocate and initialize the GTT manager.
 */
int loonggpu_gtt_mgr_init(struct ttm_resource_manager *man,
			       unsigned long p_size)
{
	struct loonggpu_device *adev;
	struct loonggpu_gtt_mgr *mgr = to_gtt_mgr(man);
	uint64_t start, size;

        adev = container_of(mgr, struct loonggpu_device, mman.gtt_mgr);

	man->use_tt = true;
	man->func = &loonggpu_gtt_mgr_func;
	ttm_resource_manager_init(man, &adev->mman.bdev, p_size);
	start = LOONGGPU_GTT_MAX_TRANSFER_SIZE * LOONGGPU_GTT_NUM_TRANSFER_WINDOWS;
	size = (adev->gmc.gart_size >> PAGE_SHIFT) - start;
	drm_mm_init(&mgr->mm, start, size);
	spin_lock_init(&mgr->lock);
	atomic64_set(&mgr->available, p_size);
	ttm_set_driver_manager(&adev->mman.bdev, TTM_PL_TT, man);
	ttm_resource_manager_set_used(man, true);
	return 0;
}

/**
 * loonggpu_gtt_mgr_fini - free and destroy GTT manager
 *
 * @man: TTM memory type manager
 *
 * Destroy and free the GTT manager, returns -EBUSY if ranges are still
 * allocated inside it.
 */
int loonggpu_gtt_mgr_fini(struct ttm_resource_manager *man)
{
	int ret;
	struct loonggpu_gtt_mgr *mgr = to_gtt_mgr(man);
	struct loonggpu_device *adev = container_of(mgr, struct loonggpu_device, mman.gtt_mgr);

	ttm_resource_manager_set_used(man, false);
	ret = ttm_resource_manager_evict_all(&adev->mman.bdev, man);
	if (ret)
		return ret;

	spin_lock(&mgr->lock);
	drm_mm_takedown(&mgr->mm);
	spin_unlock(&mgr->lock);
	ttm_resource_manager_cleanup(man);
	ttm_set_driver_manager(&adev->mman.bdev, TTM_PL_TT, NULL);
	return 0;
}

/**
 * loonggpu_gtt_mgr_has_gart_addr - Check if mem has address space
 *
 * @mem: the mem object to check
 *
 * Check if a mem object has already address space allocated.
 */
bool loonggpu_gtt_mgr_has_gart_addr(struct ttm_resource *mem)
{
	if (mem->mem_type != TTM_PL_TT)
		return true;

	struct ttm_range_mgr_node *node = to_ttm_range_mgr_node(mem);

        return drm_mm_node_allocated(&node->mm_nodes[0]);
}

/**
 * loonggpu_gtt_mgr_alloc - allocate new ranges
 *
 * @man: TTM memory type manager
 * @tbo: TTM BO we need this range for
 * @place: placement flags and restrictions
 * @mem: the resulting mem object
 *
 * Allocate the address space for a node.
 */
static int loonggpu_gtt_mgr_alloc(struct ttm_resource_manager *man,
				struct ttm_buffer_object *tbo,
				const struct ttm_place *place,
				struct ttm_resource *mem)
{
	struct loonggpu_gtt_mgr *mgr = to_gtt_mgr(man);
	struct loonggpu_device *adev = container_of(mgr, struct loonggpu_device, mman.gtt_mgr);
	struct ttm_range_mgr_node *node = to_ttm_range_mgr_node(mem);
	enum drm_mm_insert_mode mode;
	unsigned long fpfn, lpfn;
	int r;

	if (loonggpu_gtt_mgr_has_gart_addr(mem))
		return 0;

	if (place)
		fpfn = place->fpfn;
	else
		fpfn = 0;

	if (place && place->lpfn)
		lpfn = place->lpfn;
	else
		lpfn = adev->gart.num_cpu_pages;

	mode = DRM_MM_INSERT_BEST;
	if (place && place->flags & TTM_PL_FLAG_TOPDOWN)
		mode = DRM_MM_INSERT_HIGH;

	spin_lock(&mgr->lock);
	r = drm_mm_insert_node_in_range(&mgr->mm, &node->mm_nodes[0], PFN_UP(tbo->base.size),
					tbo->page_alignment, 0, fpfn, lpfn, mode);
	spin_unlock(&mgr->lock);

	if (!r)
		mem->start = node->mm_nodes[0].start;

	return r;
}

/**
 * loonggpu_gtt_mgr_new - allocate a new node
 *
 * @man: TTM memory type manager
 * @tbo: TTM BO we need this range for
 * @place: placement flags and restrictions
 * @mem: the resulting mem object
 *
 * Dummy, allocate the node but no space for it yet.
 */
static int loonggpu_gtt_mgr_new(struct ttm_resource_manager *man,
			      struct ttm_buffer_object *tbo,
			      const struct ttm_place *place,
			      struct ttm_resource **mem)
{
	struct loonggpu_gtt_mgr *mgr = container_of(man, struct loonggpu_gtt_mgr, manager);
	uint32_t num_pages = PFN_UP(tbo->base.size);
	struct ttm_range_mgr_node *node;
	int r;

	node = kzalloc(struct_size(node, mm_nodes, 1), GFP_KERNEL);
	if (!node)
		return -ENOMEM;

	ttm_resource_init(tbo, place, &node->base);
	if (!(place->flags & TTM_PL_FLAG_TEMPORARY) &&
	   ttm_resource_manager_usage(man) > man->size) {
		r = -ENOSPC;
		goto err_free;
	}

	if (place->lpfn) {
		spin_lock(&mgr->lock);
		r = drm_mm_insert_node_in_range(&mgr->mm, &node->mm_nodes[0],
						num_pages, tbo->page_alignment,
						0, place->fpfn, place->lpfn,
						DRM_MM_INSERT_BEST);
		spin_unlock(&mgr->lock);
		if (unlikely(r))
			goto err_free;

		node->base.start = node->mm_nodes[0].start;
	} else {
		node->mm_nodes[0].start = 0;
		node->mm_nodes[0].size = PFN_UP(node->base.size);
		node->base.start = LOONGGPU_BO_INVALID_OFFSET;
	}

	*mem = &node->base;
	return 0;

err_free:
	ttm_resource_fini(man, &node->base);
	kfree(node);
	return r;
}

/**
 * loonggpu_gtt_mgr_del - free ranges
 *
 * @man: TTM memory type manager
 * @tbo: TTM BO we need this range for
 * @place: placement flags and restrictions
 * @mem: TTM memory object
 *
 * Free the allocated GTT again.
 */
static void loonggpu_gtt_mgr_del(struct ttm_resource_manager *man,
			       struct ttm_resource *mem)
{
	struct loonggpu_gtt_mgr *mgr = to_gtt_mgr(man);
	struct ttm_range_mgr_node *node = to_ttm_range_mgr_node(mem);

	if (!node)
		return;
	spin_lock(&mgr->lock);
	if (drm_mm_node_allocated(&node->mm_nodes[0]))
		drm_mm_remove_node(&node->mm_nodes[0]);
	spin_unlock(&mgr->lock);

	ttm_resource_fini(man, mem);
	kfree(node);
}

int loonggpu_gtt_mgr_recover(struct loonggpu_device *ldev)
{
	struct ttm_resource_manager *man;
	struct loonggpu_gtt_mgr *mgr;
	struct ttm_range_mgr_node *node;
	struct drm_mm_node *mm_node;
	int r = 0;

	man = ttm_manager_type(&ldev->mman.bdev, TTM_PL_TT);
	mgr = to_gtt_mgr(man);

	spin_lock(&mgr->lock);
	drm_mm_for_each_node(mm_node, &mgr->mm) {
		node = container_of(mm_node, struct ttm_range_mgr_node, mm_nodes[0]);
		r = loonggpu_ttm_recover_gart(node->base.bo);
		if (r)
			break;
	}
	spin_unlock(&mgr->lock);

	return r;
}

/**
 * loonggpu_gtt_mgr_debug - dump VRAM table
 *
 * @man: TTM memory type manager
 * @printer: DRM printer to use
 *
 * Dump the table content using printk.
 */
static void loonggpu_gtt_mgr_debug(struct ttm_resource_manager *man,
				 struct drm_printer *printer)
{
	struct loonggpu_gtt_mgr *mgr = to_gtt_mgr(man);

	spin_lock(&mgr->lock);
	drm_mm_print(&mgr->mm, printer);
	spin_unlock(&mgr->lock);

	drm_printf(printer, "man size:%llu pages, gtt available:%lld pages, usage:%lluMB\n",
		   man->size, (u64)atomic64_read(&mgr->available),
		   ttm_resource_manager_usage(man) >> 20);
}

const struct ttm_resource_manager_func loonggpu_gtt_mgr_func = {
	.alloc = loonggpu_gtt_mgr_new,
	.free = loonggpu_gtt_mgr_del,
	.debug = loonggpu_gtt_mgr_debug
};
