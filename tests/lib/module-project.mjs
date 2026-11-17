/*
 * EEZ BB3+ Application
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

// The module fields of a module project (.eez-project), in the order of
// their field indexes, as EEZ Studio builds them: a module field variable is
// one field, a group (a BB3 field structure, an array of one or an array of a
// scalar) one field per scalar in it, named by its path (ain[1].value), with
// the properties of the structure member and the ones the group sets per
// field (bb3ModuleFieldValues).

const ARRAY_TYPE = /^array:(.+)$/;
const STRUCT_TYPE = /^struct:(.+)$/;

export function moduleProjectFields(project) {
    const structures = new Map((project.variables.structures ?? []).map(structure => [structure.name, structure]));
    const fields = [];

    for (const variable of project.variables.globalVariables) {
        if (variable.bb3ModuleField !== true) {
            continue;
        }
        if (!ARRAY_TYPE.test(variable.type) && !STRUCT_TYPE.test(variable.type)) {
            fields.push(variable);
            continue;
        }

        const values = new Map((variable.bb3ModuleFieldValues ?? []).map(value => [value.path, value]));

        const add = (type, size, source, path) => {
            const array = type.match(ARRAY_TYPE);
            if (array) {
                for (let i = 0; i < size; i++) {
                    addElement(array[1], source, `${path}[${i}]`);
                }
            } else {
                addElement(type, source, path);
            }
        };

        const addElement = (type, source, path) => {
            const struct = type.match(STRUCT_TYPE);
            if (struct) {
                for (const member of structures.get(struct[1]).fields) {
                    add(member.type, member.size, member, `${path}.${member.name}`);
                }
                return;
            }
            const { objID, name, description, type: _, size, bb3ModuleFieldValues, ...properties } = source;
            fields.push({ ...properties, ...values.get(path), name: path, type, bb3ModuleField: true });
        };

        add(variable.type, variable.size, variable, variable.name);
    }

    return fields;
}
