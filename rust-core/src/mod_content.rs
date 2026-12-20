//! Data-only content registry validation for MFMod v1.
//! IDs are namespaced, definitions are bounded, and cross-references must resolve
//! within the package or to the explicitly supported vanilla namespaces.
use serde_json::Value;
use std::collections::BTreeSet;

const MAX_DEFINITIONS: usize = 512;
const MAX_STRING: usize = 256;

#[derive(Debug, serde::Serialize)]
pub struct RegistrySummary {
    pub blocks: usize, pub items: usize, pub recipes: usize, pub entities: usize,
    pub biomes: usize, pub structures: usize, pub events: usize, pub resources: usize,
    pub gameplay: usize,
}

pub fn validate_content(mod_id: &str, input: &[u8]) -> Result<RegistrySummary, String> {
    if !valid_namespace(mod_id) { return Err("Namespace de mod inválido.".into()); }
    if input.is_empty() || input.len() > 4 * 1024 * 1024 {
        return Err("Definiciones vacías o superiores a 4 MiB.".into());
    }
    let root: Value = serde_json::from_slice(input)
        .map_err(|e| format!("JSON de contenido inválido: {e}"))?;
    let object = root.as_object().ok_or("El registro debe ser un objeto JSON.")?;
    const ALLOWED: &[&str] = &["blocks","items","recipes","entities","biomes","structures","events","resources","overrides","gameplay"];
    if object.keys().any(|key| !ALLOWED.contains(&key.as_str())) {
        return Err("El registro contiene una categoría desconocida.".into());
    }
    let blocks = read_definitions(&root, "blocks", mod_id, 256)?;
    let items = read_definitions(&root, "items", mod_id, 256)?;
    let recipes = read_definitions(&root, "recipes", mod_id, 512)?;
    let entities = read_definitions(&root, "entities", mod_id, 128)?;
    let biomes = read_definitions(&root, "biomes", mod_id, 64)?;
    let structures = read_definitions(&root, "structures", mod_id, 64)?;
    let events = read_definitions(&root, "events", mod_id, 128)?;
    let resources = read_resources(&root)?;
    let gameplay = validate_gameplay(&root)?;
    let resource_set: BTreeSet<String> = resources.iter().cloned().collect();
    let block_ids = ids(&blocks);
    let item_ids = ids(&items);
    validate_resource_overrides(&root, mod_id, &resource_set, &block_ids, &item_ids)?;

    for block in &blocks {
        if let Some(drop) = block.get("drop") { check_reference_or_list(drop, mod_id, &item_ids, "drop")?; }
        bounded_number(block, "hardness", 0.0, 100.0)?;
        bounded_integer(block, "stack_limit", 1, 99)?;
        if let Some(shape) = block.get("shape").and_then(Value::as_str) {
            if !["cube","slab","stairs","cross_plant","thin","pane","fence","door","trapdoor","fluid"].contains(&shape) {
                return Err("Forma de bloque no admitida.".into());
            }
        }
    }
    for item in &items {
        bounded_integer(item, "stack_limit", 1, 99)?;
        bounded_integer(item, "durability", 0, 100_000)?;
        bounded_number(item, "damage", 0.0, 1000.0)?;
        bounded_integer(item, "protection", 0, 20)?;
    }
    for recipe in &recipes {
        let output = recipe.get("output").ok_or("Receta sin output.")?;
        check_reference(output, mod_id, &item_ids, "output")?;
        bounded_integer(output, "count", 1, 999)?;
        let ingredients = recipe.get("ingredients").and_then(Value::as_array)
            .ok_or("Receta sin ingredients.")?;
        if ingredients.is_empty() || ingredients.len() > 9 {
            return Err("Ingredientes fuera de 1–9.".into());
        }
        for ingredient in ingredients {
            check_reference(ingredient, mod_id, &item_ids, "ingredient")?;
            bounded_integer(ingredient, "count", 1, 999)?;
        }
        if let Some(station) = recipe.get("station").and_then(Value::as_str) {
            if !["inventory","crafting_table","furnace","anvil","stonecutter"].contains(&station) {
                return Err("Estación de receta no admitida.".into());
            }
        }
    }
    for entity in &entities {
        bounded_number(entity, "health", 0.1, 100_000.0)?;
        bounded_number(entity, "damage", 0.0, 1000.0)?;
        bounded_number(entity, "width", 0.05, 64.0)?;
        bounded_number(entity, "height", 0.05, 128.0)?;
        if let Some(drops) = entity.get("drops") {
            let list = drops.as_array().ok_or("drops debe ser un array.")?;
            if list.len() > 32 { return Err("Demasiados drops por entidad.".into()); }
            for drop in list { check_reference(drop, mod_id, &item_ids, "entity drop")?; }
        }
    }
    for biome in &biomes {
        bounded_climate_range(biome, "temperature", -1.0, 1.0)?;
        bounded_climate_range(biome, "humidity", -1.0, 1.0)?;
        if let Some(surface) = biome.get("surface") { check_reference(surface, mod_id, &block_ids, "surface")?; }
        if let Some(filler) = biome.get("filler") { check_reference(filler, mod_id, &block_ids, "filler")?; }
    }
    for event in &events {
        if event.get("event").and_then(Value::as_str) != Some("block.break") {
            return Err("Evento no admitido; solo se permite block.break en esta API.".into());
        }
        let block = event.get("block").ok_or("Evento sin bloque de activación.")?;
        check_reference(block, mod_id, &block_ids, "event block")?;
        let actions = event.get("actions").and_then(Value::as_array)
            .ok_or("Evento sin actions.")?;
        if actions.is_empty() || actions.len() > 8 { return Err("Acciones de evento fuera del límite (1–8).".into()); }
        for action in actions {
            if action.get("type").and_then(Value::as_str) != Some("drop_item") {
                return Err("Acción de evento no permitida; solo drop_item está habilitada.".into());
            }
            let item = action.get("item").ok_or("drop_item sin item.")?;
            check_reference(item, mod_id, &item_ids, "event drop item")?;
            bounded_integer(action, "count", 1, 16)?;
            bounded_number(action, "chance", 0.0, 1.0)?;
        }
    }
    for structure in &structures {
        let placements = structure.get("blocks").and_then(Value::as_array)
            .ok_or("Estructura sin blocks.")?;
        if placements.is_empty() || placements.len() > 4096 {
            return Err("Bloques de estructura fuera del límite.".into());
        }
        for placement in placements {
            check_reference(placement, mod_id, &block_ids, "structure block")?;
            if let Some(pos) = placement.get("pos").and_then(Value::as_array) {
                if pos.len() != 3 { return Err("Posición de estructura inválida.".into()); }
                for (index, value) in pos.iter().enumerate() {
                    let coordinate = value.as_i64().ok_or("Coordenada de estructura inválida.")?;
                    let (min, max) = if index == 1 { (-64, 64) } else { (-7, 7) };
                    if coordinate < min || coordinate > max { return Err("Coordenada de estructura fuera de rango.".into()); }
                }
            } else {
                for axis in ["x","y","z"] {
                    let value = placement.get(axis).and_then(Value::as_i64).ok_or("Coordenada de estructura inválida.")?;
                    if !(-128..=128).contains(&value) { return Err("Coordenada de estructura fuera de ±128.".into()); }
                }
            }
        }
    }
    Ok(RegistrySummary {
        blocks: blocks.len(), items: items.len(), recipes: recipes.len(),
        entities: entities.len(), biomes: biomes.len(), structures: structures.len(),
        events: events.len(), resources: resources.len(), gameplay,
    })
}


fn validate_gameplay(root: &Value) -> Result<usize, String> {
    let Some(raw) = root.get("gameplay") else { return Ok(0); };
    let settings = raw.as_object().ok_or("gameplay debe ser un objeto JSON.")?;
    if settings.len() > 25 {
        return Err("Demasiados ajustes de gameplay.".into());
    }

    const INTEGER_BOUNDS: &[(&str, i64, i64)] = &[
        ("spawn.sheep", 0, 24),
        ("spawn.cow", 0, 24),
        ("spawn.bird", 0, 24),
        ("spawn.pig", 0, 24),
        ("spawn.rabbit", 0, 24),
        ("spawn.zombie", 0, 24),
        ("spawn.skeleton", 0, 24),
        ("world.entity_cap", 8, 128),
        ("world.passive_cap", 1, 64),
        ("drops.quantity", 1, 4),
    ];
    const NUMBER_BOUNDS: &[(&str, f64, f64)] = &[
        ("player.speed", 0.5, 2.0),
        ("player.jump", 0.75, 1.5),
        ("player.crouch_speed", 0.25, 1.0),
        ("entity.speed", 0.5, 2.0),
        ("entity.passive_speed", 0.5, 2.0),
        ("entity.hostile_speed", 0.5, 2.0),
        ("entity.flee_radius", 2.0, 16.0),
        ("entity.alert_radius", 4.0, 32.0),
        ("entity.spawn_radius", 1.0, 8.0),
        ("world.day_speed", 0.25, 4.0),
        ("world.spawn_interval", 30.0, 900.0),
        ("world.spawn_distance", 8.0, 48.0),
        ("drops.pickup_radius", 0.8, 4.0),
        ("drops.lifetime", 30.0, 900.0),
        ("mining.speed", 0.5, 3.0),
    ];

    for (key, value) in settings {
        if let Some((_, minimum, maximum)) =
            INTEGER_BOUNDS.iter().find(|(candidate, _, _)| *candidate == key.as_str())
        {
            let number = value.as_i64().ok_or_else(|| format!("{key} debe ser entero."))?;
            if number < *minimum || number > *maximum {
                return Err(format!("{key} fuera de rango."));
            }
            continue;
        }
        if let Some((_, minimum, maximum)) =
            NUMBER_BOUNDS.iter().find(|(candidate, _, _)| *candidate == key.as_str())
        {
            let number = value.as_f64().ok_or_else(|| format!("{key} debe ser numérico."))?;
            if !number.is_finite() || number < *minimum || number > *maximum {
                return Err(format!("{key} fuera de rango."));
            }
            continue;
        }
        return Err(format!("Ajuste de gameplay no admitido: {key}."));
    }
    Ok(settings.len())
}

fn read_definitions(root: &Value, key: &str, namespace: &str, limit: usize) -> Result<Vec<Value>, String> {
    let Some(raw) = root.get(key) else { return Ok(Vec::new()); };
    let array = raw.as_array().ok_or_else(|| format!("{key} debe ser un array."))?;
    if array.len() > limit.min(MAX_DEFINITIONS) { return Err(format!("Demasiadas definiciones en {key}.")); }
    let mut ids = BTreeSet::new();
    for definition in array {
        let object = definition.as_object().ok_or_else(|| format!("Definición inválida en {key}."))?;
        let id = definition.get("id").and_then(Value::as_str)
            .ok_or_else(|| format!("Falta id en {key}."))?;
        if !valid_namespaced_id(id, namespace) || !ids.insert(id.to_owned()) {
            return Err(format!("ID inválido o duplicado en {key}: {id}"));
        }
        if let Some(name) = definition.get("name").and_then(Value::as_str) {
            if name.trim().is_empty() || name.len() > MAX_STRING {
                return Err(format!("Nombre inválido en {key}."));
            }
        }
        if object.len() > 32 { return Err(format!("Demasiados campos en {key}.")); }
    }
    Ok(array.clone())
}

fn validate_resource_overrides(
    root: &Value,
    namespace: &str,
    resources: &BTreeSet<String>,
    block_ids: &BTreeSet<String>,
    item_ids: &BTreeSet<String>,
) -> Result<(), String> {
    let Some(raw) = root.get("overrides") else { return Ok(()); };
    let entries = raw.as_array().ok_or("overrides debe ser un array.")?;
    if entries.len() > 128 { return Err("Demasiados reemplazos de recursos.".into()); }
    let mut targets = BTreeSet::new();
    for entry in entries {
        let kind = entry.get("type").and_then(Value::as_str)
            .ok_or("Reemplazo sin type.")?;
        let target = entry.get("target").and_then(Value::as_str)
            .ok_or("Reemplazo sin target.")?;
        let path = entry.get("path").and_then(Value::as_str)
            .ok_or("Reemplazo sin path.")?;
        if !["block_texture", "item_icon"].contains(&kind)
            || !valid_namespaced_id(target, namespace)
            || !resources.contains(path)
            || path.len() > 240
            || !targets.insert((kind.to_owned(), target.to_owned(),
                entry.get("face").and_then(Value::as_str).unwrap_or("all").to_owned())) {
            return Err("Tipo, target, ruta o duplicado de reemplazo inválido.".into());
        }
        let target_namespace = target.split_once(':').map(|pair| pair.0).unwrap_or("");
        if target_namespace == namespace {
            let known = if kind == "block_texture" {
                block_ids.contains(target)
            } else {
                item_ids.contains(target) || block_ids.contains(target)
            };
            if !known { return Err(format!("Target de reemplazo local no resuelto: {target}")); }
        }
        if kind == "block_texture" {
            let face = entry.get("face").and_then(Value::as_str).unwrap_or("all");
            if !["all", "top", "side", "bottom"].contains(&face) {
                return Err("face de reemplazo no admitida.".into());
            }
        }
    }
    Ok(())
}

fn read_resources(root: &Value) -> Result<Vec<String>, String> {
    let Some(raw) = root.get("resources") else { return Ok(Vec::new()); };
    let array = raw.as_array().ok_or("resources debe ser un array.")?;
    if array.len() > 2048 { return Err("Demasiados recursos declarados.".into()); }
    let mut paths = BTreeSet::new();
    for value in array {
        let path = value.as_str().ok_or("Ruta de recurso inválida.")?;
        if path.len() > 240 || !path.starts_with("assets/") || path.contains("..")
            || path.contains('\\') || path.contains(':') || path.starts_with('/')
            || !paths.insert(path.to_owned()) {
            return Err(format!("Ruta de recurso insegura o duplicada: {path}"));
        }
    }
    Ok(paths.into_iter().collect())
}
fn ids(values: &[Value]) -> BTreeSet<String> {
    values.iter().filter_map(|v| v.get("id").and_then(Value::as_str).map(str::to_owned)).collect()
}
fn check_reference_or_list(value: &Value, namespace: &str, local: &BTreeSet<String>, field: &str) -> Result<(), String> {
    if let Some(list) = value.as_array() {
        if list.is_empty() || list.len() > 4 { return Err(format!("{field} fuera del límite.")); }
        for item in list { check_reference(item, namespace, local, field)?; }
        Ok(())
    } else {
        check_reference(value, namespace, local, field)
    }
}
fn check_reference(value: &Value, namespace: &str, local: &BTreeSet<String>, field: &str) -> Result<(), String> {
    let maybe_id = if value.is_string() { value.as_str() }
        else { value.get("id").or_else(|| value.get("block")).and_then(Value::as_str) };
    let id = maybe_id.ok_or_else(|| format!("Referencia {field} sin ID."))?;
    if !valid_namespaced_id(id, namespace) {
        return Err(format!("Referencia {field} con namespace inválido: {id}"));
    }
    let id_namespace = id.split_once(':').map(|pair| pair.0).unwrap_or("");
    if id_namespace == namespace && !local.contains(id) {
        return Err(format!("Referencia {field} no resuelta: {id}"));
    }
    if id_namespace != namespace && id_namespace != "minecraft" && id_namespace != "minefade" {
        return Err(format!("Namespace externo no permitido: {id_namespace}"));
    }
    Ok(())
}
fn bounded_number(value: &Value, key: &str, min: f64, max: f64) -> Result<(), String> {
    if let Some(raw) = value.get(key) {
        let number = raw.as_f64().ok_or_else(|| format!("{key} debe ser numérico."))?;
        if !number.is_finite() || number < min || number > max { return Err(format!("{key} fuera de rango.")); }
    }
    Ok(())
}
fn bounded_climate_range(value: &Value, key: &str, min: f64, max: f64) -> Result<(), String> {
    if let Some(raw) = value.get(key) {
        if let Some(range) = raw.as_array() {
            if range.len() != 2 { return Err(format!("{key} debe contener mínimo y máximo.")); }
            let low = range[0].as_f64().ok_or_else(|| format!("{key} debe ser numérico."))?;
            let high = range[1].as_f64().ok_or_else(|| format!("{key} debe ser numérico."))?;
            if !low.is_finite() || !high.is_finite() || low < min || high > max || low > high { return Err(format!("{key} fuera de rango.")); }
        } else {
            let number = raw.as_f64().ok_or_else(|| format!("{key} debe ser un rango numérico."))?;
            if !number.is_finite() || number < min || number > max { return Err(format!("{key} fuera de rango.")); }
        }
    }
    Ok(())
}
fn bounded_integer(value: &Value, key: &str, min: i64, max: i64) -> Result<(), String> {
    if let Some(raw) = value.get(key) {
        let number = raw.as_i64().ok_or_else(|| format!("{key} debe ser entero."))?;
        if number < min || number > max { return Err(format!("{key} fuera de rango.")); }
    }
    Ok(())
}
fn valid_namespace(value: &str) -> bool {
    !value.is_empty() && value.len() <= 64 && value.as_bytes()[0].is_ascii_lowercase()
        && value.bytes().all(|c| c.is_ascii_lowercase() || c.is_ascii_digit() || b"_.-".contains(&c))
}
fn valid_namespaced_id(value: &str, expected: &str) -> bool {
    let Some((namespace, path)) = value.split_once(':') else { return false; };
    !path.is_empty() && path.len() <= 64
        && (namespace == expected || namespace == "minecraft" || namespace == "minefade")
        && path.bytes().all(|c| c.is_ascii_lowercase() || c.is_ascii_digit() || b"_.-".contains(&c))
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn validates_namespaced_content_and_cross_references() {
        let json = br#"{"blocks":[{"id":"crystals:crystal_block","name":"Crystal","shape":"cube","hardness":3.0,"drop":"crystals:crystal"}],"items":[{"id":"crystals:crystal","name":"Crystal","stack_limit":64}],"recipes":[{"id":"crystals:crystal_recipe","name":"Crystal recipe","output":{"id":"crystals:crystal","count":1},"ingredients":[{"id":"minecraft:stone","count":2}]}],"entities":[{"id":"crystals:golem","name":"Crystal golem","health":30,"damage":4,"width":1.2,"height":2.4,"drops":[{"id":"crystals:crystal"}]}],"biomes":[{"id":"crystals:crystal_caves","name":"Crystal caves","temperature":0.3,"humidity":0.4,"surface":"crystals:crystal_block"}],"structures":[{"id":"crystals:crystal_shrine","name":"Shrine","blocks":[{"id":"crystals:crystal_block","x":0,"y":0,"z":0}]}],"resources":["assets/textures/crystal.rgba"]}"#;
        let summary = validate_content("crystals", json).unwrap();
        assert_eq!(summary.blocks, 1);
        assert_eq!(summary.resources, 1);
    }
    #[test]
    fn rejects_duplicate_ids_bad_namespace_and_missing_local_references() {
        let duplicate = br#"{"items":[{"id":"addon:gem","name":"Gem"},{"id":"addon:gem","name":"Other"}]}"#;
        assert!(validate_content("addon", duplicate).unwrap_err().contains("duplicado"));
        let wrong = br#"{"items":[{"id":"other:gem","name":"Gem"}]}"#;
        assert!(validate_content("addon", wrong).is_err());
        let missing = br#"{"blocks":[{"id":"addon:ore","name":"Ore","drop":"addon:missing"}]}"#;
        assert!(validate_content("addon", missing).unwrap_err().contains("no resuelta"));
    }
    #[test]
    fn accepts_legacy_v3_biome_ranges_and_structure_positions() {
        let json = br#"{"blocks":[{"id":"addon:stone"}],"biomes":[{"id":"addon:caves","temperature":[-0.4,0.8],"humidity":[0.1,0.9],"surface":"addon:stone"}],"structures":[{"id":"addon:shrine","blocks":[{"block":"addon:stone","pos":[0,3,-2]}]}]}"#;
        assert!(validate_content("addon", json).is_ok());
    }
    #[test]
    fn rejects_bad_legacy_v3_climate_and_unresolved_structure_block() {
        let climate = br#"{"biomes":[{"id":"addon:caves","temperature":[0.8,-0.4]}]}"#;
        assert!(validate_content("addon", climate).is_err());
        let structure = br#"{"blocks":[{"id":"addon:stone"}],"structures":[{"id":"addon:shrine","blocks":[{"block":"addon:missing","pos":[0,0,0]}]}]}"#;
        assert!(validate_content("addon", structure).unwrap_err().contains("no resuelta"));
    }
    #[test]
    fn validates_safe_block_break_event_actions() {
        let valid = br#"{"blocks":[{"id":"addon:ore"}],"items":[{"id":"addon:gem"}],"events":[{"id":"addon:ore_drop","event":"block.break","block":"addon:ore","actions":[{"type":"drop_item","item":"addon:gem","count":2,"chance":0.75}]}]}"#;
        let summary = validate_content("addon", valid).unwrap();
        assert_eq!(summary.events, 1);
        let unsupported = br#"{"blocks":[{"id":"addon:ore"}],"events":[{"id":"addon:script","event":"block.break","block":"addon:ore","actions":[{"type":"run_script","code":"os.execute('bad')"}]}]}"#;
        assert!(validate_content("addon", unsupported).unwrap_err().contains("Acción"));
        let missing = br#"{"blocks":[{"id":"addon:ore"}],"events":[{"id":"addon:bad","event":"block.break","block":"addon:ore","actions":[{"type":"drop_item","item":"addon:missing","count":1}]}]}"#;
        assert!(validate_content("addon", missing).unwrap_err().contains("no resuelta"));
    }

    #[test]
    fn validates_vanilla_texture_and_icon_overrides_with_declared_resources() {
        let valid = br#"{"blocks":[{"id":"addon:stone","name":"Stone"}],"items":[{"id":"addon:gem","name":"Gem"}],"resources":["assets/textures/stone.rgba","assets/icons/gem.rgba"],"overrides":[{"type":"block_texture","target":"minecraft:stone","face":"all","path":"assets/textures/stone.rgba"},{"type":"item_icon","target":"addon:gem","path":"assets/icons/gem.rgba"}]}"#;
        assert!(validate_content("addon", valid).is_ok());
    }

    #[test]
    fn rejects_undeclared_or_unknown_resource_overrides() {
        let missing = br#"{"overrides":[{"type":"block_texture","target":"minecraft:stone","path":"assets/textures/missing.rgba"}]}"#;
        assert!(validate_content("addon", missing).unwrap_err().contains("ruta"));
        let unknown = br#"{"resources":["assets/textures/x.rgba"],"overrides":[{"type":"execute_code","target":"minecraft:stone","path":"assets/textures/x.rgba"}]}"#;
        assert!(validate_content("addon", unknown).is_err());
    }


    #[test]
    fn validates_canonical_gameplay_json_settings_and_ranges() {
        let valid = br#"{"gameplay":{
            "spawn.sheep":4,
            "spawn.rabbit":2,
            "player.speed":1.25,
            "player.jump":1.1,
            "entity.alert_radius":18.0,
            "world.entity_cap":96,
            "world.spawn_interval":120.0,
            "world.spawn_distance":24.0,
            "world.passive_cap":20,
            "drops.quantity":2,
            "drops.lifetime":240.0,
            "mining.speed":1.5
        }}"#;
        let summary = validate_content("addon", valid).unwrap();
        assert_eq!(summary.gameplay, 12);
    }

    #[test]
    fn rejects_unknown_non_numeric_fractional_and_out_of_range_gameplay_settings() {
        let unknown = br#"{"gameplay":{"player.fly":1.0}}"#;
        assert!(validate_content("addon", unknown).unwrap_err().contains("no admitido"));
        let non_numeric = br#"{"gameplay":{"player.speed":"fast"}}"#;
        assert!(validate_content("addon", non_numeric).unwrap_err().contains("numérico"));
        let fractional_integer = br#"{"gameplay":{"spawn.sheep":2.5}}"#;
        assert!(validate_content("addon", fractional_integer).unwrap_err().contains("entero"));
        let out_of_range = br#"{"gameplay":{"world.entity_cap":512}}"#;
        assert!(validate_content("addon", out_of_range).unwrap_err().contains("rango"));
        let invalid_interval = br#"{"gameplay":{"world.spawn_interval":0.0}}"#;
        assert!(validate_content("addon", invalid_interval).unwrap_err().contains("rango"));
    }

    #[test]
    fn minefade_frontier_demo_is_a_real_v1_content_registry_fixture() {
        let blocks: serde_json::Value = serde_json::from_str(include_str!(
            "../../examples/frontier_demo/data/blocks.json"
        )).unwrap();
        let items: serde_json::Value = serde_json::from_str(include_str!(
            "../../examples/frontier_demo/data/items.json"
        )).unwrap();
        let recipes: serde_json::Value = serde_json::from_str(include_str!(
            "../../examples/frontier_demo/data/recipes.json"
        )).unwrap();
        let events: serde_json::Value = serde_json::from_str(include_str!(
            "../../examples/frontier_demo/data/events.json"
        )).unwrap();
        let registry = serde_json::json!({
            "blocks": blocks,
            "items": items,
            "recipes": recipes,
            "events": events,
            "resources": ["assets/textures/frontier_crystal.rgba"]
        });
        let bytes = serde_json::to_vec(&registry).unwrap();
        let summary = validate_content("frontier_demo", &bytes).unwrap();
        assert_eq!(summary.blocks, 1);
        assert_eq!(summary.items, 2);
        assert_eq!(summary.recipes, 1);
        assert_eq!(summary.events, 1);
        assert_eq!(summary.resources, 1);
    }

    #[test]
    fn rejects_traversal_and_unbounded_definitions() {
        let unsafe_resource = br#"{"resources":["assets/../../private"]}"#;
        assert!(validate_content("addon", unsafe_resource).is_err());
        let too_many = format!(r#"{{"blocks":[{}]}}"#,
            (0..513).map(|i| format!(r#"{{"id":"addon:b{i}","name":"Block"}}"#))
                .collect::<Vec<_>>().join(","));
        assert!(validate_content("addon", too_many.as_bytes()).unwrap_err().contains("Demasiadas"));
    }
}
