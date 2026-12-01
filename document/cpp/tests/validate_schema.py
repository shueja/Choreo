import argparse
import copy
import json
from pathlib import Path

from jsonschema import Draft202012Validator, FormatChecker
from referencing import Registry, Resource


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("build_directory", type=Path)
    args = parser.parse_args()
    schemas_directory = Path(__file__).resolve().parents[2]
    schemas = {}
    registry = Registry()
    for path in schemas_directory.glob("*.schema.json"):
        schema = json.loads(path.read_text(encoding="utf-8"))
        Draft202012Validator.check_schema(schema)
        schemas[path.name] = schema
        registry = registry.with_resource(schema["$id"], Resource.from_contents(schema))
    for schema_name, document_name in (
        ("project.schema.json", "schema-project.json"),
        ("trajectory.schema.json", "schema-trajectory.json"),
    ):
        document = json.loads((args.build_directory / document_name).read_text(encoding="utf-8"))
        validator = Draft202012Validator(
            schemas[schema_name],
            registry=registry,
            format_checker=FormatChecker(),
        )
        validator.validate(document)
        if schema_name == "trajectory.schema.json":
            invalid_command = copy.deepcopy(document)
            wait_data = invalid_command["events"][0]["event"]["data"]["commands"][1]["data"]
            wait_data["extra"] = True
            if validator.is_valid(invalid_command):
                raise AssertionError("Event commands must reject unexpected data")
            invalid_command = copy.deepcopy(document)
            invalid_command["events"][0]["event"]["type"] = "unknown"
            if validator.is_valid(invalid_command):
                raise AssertionError("Event commands must reject unknown types")
            invalid = copy.deepcopy(document)
            stop = next(
                constraint
                for constraint in invalid["params"]["constraints"]
                if constraint["data"]["type"] == "StopPoint"
            )
            stop["to"] = "last"
            if validator.is_valid(invalid):
                raise AssertionError("StopPoint must not accept a waypoint range")
            invalid = copy.deepcopy(document)
            point = next(
                constraint
                for constraint in invalid["params"]["constraints"]
                if constraint["data"]["type"] == "PointAt"
            )
            point["data"]["flip"] = "true"
            if validator.is_valid(invalid):
                raise AssertionError("PointAt flip must be a boolean")
    print("Serialized project and trajectory conform to their schemas")


if __name__ == "__main__":
    main()