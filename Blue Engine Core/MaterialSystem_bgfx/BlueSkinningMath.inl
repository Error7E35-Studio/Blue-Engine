// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 仿射位置和逆转置法线矩阵共享同一套真实骨骼姿态。
// Positions and inverse-transpose normals share the same actual affine bone
// pose.
void ComposeAffine(float *out, const float *a, const float *b) {
  Blue::Math::ComposeAffine(out,a,b);
}
bool NormalMatrix(float *out, const float *m) {
  out[0] = m[5] * m[10] - m[6] * m[9];
  out[1] = m[6] * m[8] - m[4] * m[10];
  out[2] = m[4] * m[9] - m[5] * m[8];
  out[3] = m[2] * m[9] - m[1] * m[10];
  out[4] = m[0] * m[10] - m[2] * m[8];
  out[5] = m[1] * m[8] - m[0] * m[9];
  out[6] = m[1] * m[6] - m[2] * m[5];
  out[7] = m[2] * m[4] - m[0] * m[6];
  out[8] = m[0] * m[5] - m[1] * m[4];
  const float determinant = m[0] * out[0] + m[1] * out[1] + m[2] * out[2];
  if (!std::isfinite(determinant) || std::abs(determinant) < 1e-12f)
    return false;
  for (int i = 0; i < 9; ++i)
    out[i] /= determinant;
  return true;
}
void TransformNormal(const float *matrix, const float *normal, float *out) {
  for (int row = 0; row < 3; ++row)
    out[row] = matrix[row * 3] * normal[0] + matrix[row * 3 + 1] * normal[1] +
               matrix[row * 3 + 2] * normal[2];
}
struct SkinRun { uint32_t first, count, bone; };
struct SkinPlan {
  std::vector<uint32_t> usedBones;
  std::vector<SkinRun> runs;
  std::vector<uint8_t> batched;
  bool unweighted = false;
};
SkinPlan PlanSkinning(const std::vector<BlueModelVertex> &vertices, size_t boneCount) {
  SkinPlan plan;
  plan.batched.resize(vertices.size());
  std::vector<uint8_t> used(boneCount);
  for (const auto &v : vertices) {
    if (!v.influenceCount) plan.unweighted = true;
    for (uint32_t i = 0; i < v.influenceCount; ++i)
      if (v.bones[i] < used.size()) used[v.bones[i]] = 1;
  }
  for (uint32_t i = 0; i < used.size(); ++i)
    if (used[i]) plan.usedBones.push_back(i);
  for (size_t i = 0; i < vertices.size();) {
    const auto &v = vertices[i];
    if (v.influenceCount != 1 || v.weights[0] != 1.f) { ++i; continue; }
    size_t end = i + 1;
    while (end < vertices.size() && vertices[end].influenceCount == 1 &&
           vertices[end].weights[0] == 1.f && vertices[end].bones[0] == v.bones[0]) ++end;
    if (end - i >= 4) {
      plan.runs.push_back({uint32_t(i), uint32_t(end - i), v.bones[0]});
      std::fill(plan.batched.begin() + i, plan.batched.begin() + end, uint8_t(1));
    }
    i = end;
  }
  return plan;
}
bool PrepareSkinning(const SkinPlan &plan, const std::vector<BlueModelBone> &bones,
                     const BlueModelRenderPose &pose,
                     std::vector<std::array<float,12>> &positions,
                     std::vector<std::array<float,9>> &normals, float *poseNormal) {
  positions.resize(pose.boneCount ? bones.size() : 1);
  normals.resize(positions.size());
  if (!pose.boneCount) {
    std::copy_n(pose.transform,12,positions[0].data());
    return NormalMatrix(normals[0].data(),pose.transform);
  }
  if (plan.unweighted && !NormalMatrix(poseNormal,pose.transform)) return false;
  for (auto bone : plan.usedBones) {
    ComposeAffine(positions[bone].data(),pose.bones + bone * 12,bones[bone].inverseBind);
    if (!NormalMatrix(normals[bone].data(),positions[bone].data())) return false;
  }
  return true;
}
void AffineNormal(const float *normal, float *matrix) {
  for (int row = 0; row < 3; ++row) {
    std::copy_n(normal + row * 3,3,matrix + row * 4);
    matrix[row * 4 + 3] = 0.f;
  }
}
template<class Vertex>
void BatchSkinning(const SkinPlan &plan, const std::vector<BlueModelVertex> &input,
                   const BlueModelRenderPose &pose,
                   const std::vector<std::array<float,12>> &positions,
                   const std::vector<std::array<float,9>> &normals,
                   std::vector<Vertex> &output, std::vector<std::array<float,3>> &directions) {
  if (input.empty()) return;
  if (!pose.boneCount) {
    Blue::Math::TransformPoints(output[0].position,sizeof(Vertex),pose.transform,
                               input[0].position,sizeof(BlueModelVertex),uint32_t(input.size()));
    float normal[12];AffineNormal(normals[0].data(),normal);
    Blue::Math::TransformPoints(directions[0].data(),sizeof(directions[0]),normal,
                               input[0].normal,sizeof(BlueModelVertex),uint32_t(input.size()));
    return;
  }
  for (const auto &run : plan.runs) {
    Blue::Math::TransformPoints(output[run.first].position,sizeof(Vertex),positions[run.bone].data(),
                               input[run.first].position,sizeof(BlueModelVertex),run.count);
    float normal[12];AffineNormal(normals[run.bone].data(),normal);
    Blue::Math::TransformPoints(directions[run.first].data(),sizeof(directions[0]),normal,
                               input[run.first].normal,sizeof(BlueModelVertex),run.count);
  }
}
