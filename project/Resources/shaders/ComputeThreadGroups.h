#ifndef CG2_COMPUTE_THREAD_GROUPS_H
#define CG2_COMPUTE_THREAD_GROUPS_H

// C++のDispatchとHLSLのnumthreadsで、同じグループ内スレッド数を使う。
#define CG2_PARTICLE_THREADS_PER_GROUP 256
#define CG2_SKINNING_THREADS_PER_GROUP 256

// GPUパーティクルのフリーリストを初期化・更新・消費する全シェーダーの上限。
#define CG2_GPU_PARTICLE_CAPACITY 1024

#endif
