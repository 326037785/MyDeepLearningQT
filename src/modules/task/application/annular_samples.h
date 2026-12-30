#pragma once

#include <common/geometry/annular.h>
#include <memory>
#include <string>
#include <unordered_map>

class QString;
namespace jocelin::meta { struct AiMetaData; }
namespace jocelin::inference { struct InferenceTarget; }

namespace studio {
using TrainingRings = std::unordered_map<std::string, jocelin::geo::Annulus>;

struct TaskNodeConfig;
TrainingRings training_rings(const TaskNodeConfig& task);

// One shared geometry per sequential job. Callbacks keep it alive across batches.
struct AnnularMaps;
using AnnularCache = std::shared_ptr<AnnularMaps>;
AnnularCache make_annular_cache();

void prepare_annular_sample(jocelin::meta::AiMetaData& sample, jocelin::geo::Annulus ring,
                            const QString& temporary_directory, int classes, const AnnularCache& cache);
void set_annular_mapping(jocelin::inference::InferenceTarget& target, jocelin::geo::Annulus ring, const AnnularCache& cache);
} // namespace studio
