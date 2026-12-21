#pragma once

#include <common/geometry/annular.h>
#include <string>
#include <unordered_map>

class QString;
namespace jocelin::meta { struct AiMetaData; }
namespace jocelin::inference { struct InferenceTarget; }

namespace studio {
using TrainingRings = std::unordered_map<std::string, jocelin::geo::Annulus>;

void prepare_annular_sample(jocelin::meta::AiMetaData& sample, jocelin::geo::Annulus ring,
                            const QString& temporary_directory, int classes);
void set_annular_mapping(jocelin::inference::InferenceTarget& target, jocelin::geo::Annulus ring);
} // namespace studio
