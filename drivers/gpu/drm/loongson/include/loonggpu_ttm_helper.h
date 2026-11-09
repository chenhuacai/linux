#ifndef __LOONGGPU_TTM_HELPER_H__
#define __LOONGGPU_TTM_HELPER_H__

#include <drm/ttm/ttm_tt.h>
#include <drm/ttm/ttm_device.h>

unsigned long loonggpu_ttm_io_mem_pfn_buddy(struct ttm_buffer_object *bo,
					unsigned long page_offset);

struct loonggpu_vram_mgr_resource {
	struct ttm_resource base;
	struct list_head blocks;
	unsigned long flags;
};

struct loonggpu_res_cursor {
	uint64_t	start;
	uint64_t	size;
	uint64_t	remaining;
	void		*node;
	uint32_t	mem_type;
};

struct ttm_bo_global_ref;
struct drm_global_reference;
struct loonggpu_device;

int loonggpu_ttm_backend_bind(struct ttm_device *bdev, struct ttm_tt *ttm, struct ttm_resource *bo_mem);

/*
 * fix case 1/10/13
 */
#define DRM_FILE_PAGE_OFFSET (0x100000000ULL >> PAGE_SHIFT)

static inline int lg_ttm_bo_pipeline_move(struct ttm_buffer_object *bo,
					  struct dma_fence *fence,
					  bool evict, struct ttm_resource *new_mem)
{
	int r;

	if (bo->type == ttm_bo_type_kernel)
		r = ttm_bo_move_accel_cleanup(bo, fence, true, false, new_mem);
	else
		r = ttm_bo_move_accel_cleanup(bo, fence, evict, true, new_mem);

	return r;
}

void loonggpu_res_first(struct ttm_resource *res,
		     uint64_t start, uint64_t size,
		     struct loonggpu_res_cursor *cur);
void loonggpu_res_next(struct loonggpu_res_cursor *cur, uint64_t size);

static inline u64
loonggpu_vram_mgr_block_start(struct gpu_buddy_block *block)
{
	return gpu_buddy_block_offset(block);
}

static inline u64
loonggpu_vram_mgr_block_size(struct gpu_buddy_block *block)
{
	return (u64)PAGE_SIZE << gpu_buddy_block_order(block);
}

static inline struct loonggpu_vram_mgr_resource *
to_loonggpu_vram_mgr_resource(struct ttm_resource *res)
{
	return container_of(res, struct loonggpu_vram_mgr_resource, base);
}

static inline int lg_ttm_sg_tt_init(
				    struct ttm_tt *ttm,
				    u64	abo_flags,
				    struct ttm_buffer_object *bo,
				    uint32_t page_flags, bool wc_support)
{
	enum ttm_caching caching;
	if (abo_flags & LOONGGPU_GEM_CREATE_CPU_GTT_USWC && wc_support)
		caching = ttm_write_combined;
	else
		caching = ttm_cached;

	/* allocate space for the uninitialized page entries */
	return ttm_sg_tt_init(ttm, bo, page_flags, caching);
}

#endif /* __LOONGGPU_TTM_HELPER_H__ */
