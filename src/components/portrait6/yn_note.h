/* Callback-owned diagnostics. Read worker output only after acquiring DONE. */
struct yn_job_note {
 int kind,dir,elapsed,head_ms,age,n,score,head_score,accepted,queued,predicted,wide,quiet;
 int rescue,reject,result_id,next_id,wake_ms,run_ms,done_ms,still_ms,skip_full,skip_local,small_hold,ref_x,ref_y,ref_w,ref_h,det_x,det_y,det_w,det_h,texture;
};
extern struct yn_job_note yn_note;
