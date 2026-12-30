#!/usr/bin/env python3

# Synopsis:
# Print a copy of a C file with a call before each statement that announces its line,
# and a call after each statement for each variable it may have set.
# Every insertion goes on the line of the code it belongs to, so no line moves,
# and the copy's __LINE__, compile errors and debug lines all match the original.

# Usage:
# trace_lines.py main.c > traced.c
# The calls are declared in program-support/worlds_trace.h, which the copy must include first.

# Example:
# Line 13's `int x = walk(2);` becomes
# `__worlds_line(__worlds_frame, 13); int x = walk(2); __worlds_set(13, "x", x);`

import sys
from importlib.machinery import PathFinder
from importlib.util import module_from_spec


# Importing the tree_sitter and tree_sitter_c packages loads typing and importlib.resources,
# which take most of the script's time, so only their compiled modules are loaded.
def binding(package):
    location = PathFinder.find_spec(package).submodule_search_locations
    spec = PathFinder.find_spec(package + "._binding", location)
    module = module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


tree_sitter = binding("tree_sitter")
Language, Parser = tree_sitter.Language, tree_sitter.Parser

STATEMENTS = {
    "expression_statement", "declaration", "return_statement", "if_statement", "while_statement",
    "do_statement", "for_statement", "switch_statement", "break_statement", "continue_statement",
    "goto_statement",
}

# A callee may free a pointer passed to it, and a freed string can't be read.
FREEING_FUNCTIONS = {"free", "realloc"}


def line(node):
    return node.start_point[0] + 1


def text(node):
    return node.text.decode()


# The identifier a declarator declares, through any pointers and array brackets.
def declared_name(declarator):
    while declarator is not None and declarator.type in ("pointer_declarator", "array_declarator", "parenthesized_declarator"):
        declarator = declarator.child_by_field_name("declarator") or (declarator.named_children or [None])[-1]
    if declarator is not None and declarator.type == "identifier":
        return text(declarator)
    return None


def storage(declaration):
    return {text(c) for c in declaration.children if c.type == "storage_class_specifier"}


class Rewriter:
    def __init__(self, source):
        self.source = source
        self.tree = Parser(Language(binding("tree_sitter_c").language())).parse(source)
        self.inserts = []
        self.globals = set()

    def insert(self, offset, code):
        # Insertions at the same place keep the order they were made in.
        self.inserts.append((offset, len(self.inserts), code))

    def output(self):
        out = []
        last = 0
        for offset, _, code in sorted(self.inserts):
            out.append(self.source[last:offset].decode())
            out.append(code)
            last = offset
        out.append(self.source[last:].decode())
        return "".join(out)

    def rewrite(self):
        functions = []
        for node in self.tree.root_node.named_children:
            if node.type == "declaration" and "register" not in storage(node):
                for declarator in node.children_by_field_name("declarator"):
                    if declarator.type == "init_declarator":
                        declarator = declarator.child_by_field_name("declarator")
                    name = declared_name(declarator)
                    if name:
                        self.globals.add(name)
            elif node.type == "function_definition":
                functions.append(node)
        for function in functions:
            self.function(function)
        return self.output()

    # The names of every variable the function can see: the file's globals, its parameters and its locals.
    # Only these are reported, because any other name (a macro, an enum's value) can't be read as a variable.
    def known_names(self, function, parameters):
        names = set(self.globals) | set(parameters)
        stack = [function.child_by_field_name("body")]
        while stack:
            node = stack.pop()
            if node.type == "declaration":
                if "register" in storage(node):
                    continue
                for declarator in node.children_by_field_name("declarator"):
                    if declarator.type == "init_declarator":
                        declarator = declarator.child_by_field_name("declarator")
                    name = declared_name(declarator)
                    if name:
                        names.add(name)
            stack.extend(node.named_children)
        return names

    def function(self, function):
        body = function.child_by_field_name("body")
        declarator = function.child_by_field_name("declarator")
        while declarator is not None and declarator.type != "function_declarator":
            declarator = declarator.child_by_field_name("declarator")
        if body is None or declarator is None:
            return
        parameters = []
        parameter_list = declarator.child_by_field_name("parameters")
        for parameter in parameter_list.named_children if parameter_list else []:
            if parameter.type == "parameter_declaration":
                name = declared_name(parameter.child_by_field_name("declarator"))
                if name:
                    parameters.append(name)
        self.names = self.known_names(function, parameters)

        # Each call of the function has its own frame. The parameters are reported on the line that names the function.
        self.insert(body.start_byte + 1, " const int __worlds_frame = __worlds_enter();" + self.set_statements(line(declarator), parameters))
        self.block(body)

    def block(self, block):
        for child in block.named_children:
            self.statement(child, True)

    def statement(self, node, braced):
        kind = node.type
        if kind == "compound_statement":
            self.block(node)
            return
        if kind == "labeled_statement":
            # The call goes after the label, so a goto to the label announces the line.
            inner = [c for c in node.named_children if c.type in STATEMENTS or c.type in ("compound_statement", "labeled_statement")]
            if inner:
                self.statement(inner[-1], braced)
            return
        if kind.startswith("preproc_"):
            for child in node.named_children:
                self.statement(child, True)
            return
        if kind not in STATEMENTS:
            return
        if kind == "expression_statement" and not node.named_children:
            return

        n = line(node)
        before = "__worlds_line(__worlds_frame, %d); " % n
        after = ""
        if kind == "expression_statement":
            after = self.set_statements(n, self.targets(node))
        elif kind == "declaration":
            if not any(c.type != "function_declarator" for c in node.children_by_field_name("declarator")):
                return
            if not storage(node) & {"static", "extern"}:
                after = self.set_statements(n, self.declaration_targets(node))
        elif kind == "while_statement":
            # The condition announces the line each time it is checked.
            before = ""
            self.wrap_condition(node.child_by_field_name("condition"), n, True)
        elif kind == "do_statement":
            condition = node.child_by_field_name("condition")
            self.wrap_condition(condition, line(condition), True)
        elif kind == "if_statement":
            self.wrap_condition(node.child_by_field_name("condition"), n, False)
        elif kind == "for_statement":
            self.for_parts(node, n)

        if not braced and kind != "declaration":
            before, after = "{ " + before, after + " }"
        if before:
            self.insert(node.start_byte, before)

        for field in ("consequence", "body"):
            child = node.child_by_field_name(field)
            if child is not None:
                if kind == "switch_statement":
                    self.switch_body(child)
                else:
                    self.statement(child, False)
        alternative = node.child_by_field_name("alternative")
        if alternative is not None:
            for child in alternative.named_children:
                self.statement(child, False)

        if after:
            self.insert(node.end_byte, after)

    def switch_body(self, body):
        for case in body.named_children:
            if case.type == "case_statement":
                value = case.child_by_field_name("value")
                for child in case.named_children:
                    if value is None or child.id != value.id:
                        self.statement(child, True)
            else:
                self.statement(case, True)

    # Puts calls inside a condition, which runs each time an if, while or do checks it.
    def wrap_condition(self, condition, n, announce):
        if condition is None or len(condition.children) < 3:
            return
        names = self.targets(condition)
        if not announce and not names:
            return
        start = condition.children[0].end_byte
        end = condition.children[-1].start_byte
        self.insert(start, "__extension__ ({ %sint __worlds_condition = !!(" % ("__worlds_line(__worlds_frame, %d); " % n if announce else ""))
        self.insert(end, ");%s __worlds_condition; })" % self.set_statements(n, names))

    def for_parts(self, node, n):
        initializer = node.child_by_field_name("initializer")
        condition = node.child_by_field_name("condition")
        update = node.child_by_field_name("update")
        if initializer is not None and initializer.type == "declaration":
            names = self.declaration_targets(initializer)
            declarators = initializer.children_by_field_name("declarator")
            if names and declarators:
                # A for's first part can only declare, so one more declarator reports what the others set.
                self.insert(declarators[-1].end_byte, ", *__worlds_reported = (%s, (void *)0)" % self.set_expressions(n, names))
        elif initializer is not None:
            names = self.targets(initializer)
            if names:
                self.insert(initializer.end_byte, ", %s" % self.set_expressions(n, names))
        if condition is not None:
            names = self.targets(condition)
            if names:
                self.insert(condition.start_byte, "__extension__ ({ int __worlds_condition = !!(")
                self.insert(condition.end_byte, ");%s __worlds_condition; })" % self.set_statements(n, names))
        # The for's line is announced again each time the loop goes round, before its last part runs.
        if update is not None:
            names = self.targets(update)
            self.insert(update.start_byte, "__worlds_line(__worlds_frame, %d), (" % n)
            self.insert(update.end_byte, ")" + "".join(", " + self.set_expression(n, name) for name in names))
        else:
            closing = [c for c in node.children if c.type == ")"]
            if closing:
                self.insert(closing[0].start_byte, "__worlds_line(__worlds_frame, %d)" % n)

    def declaration_targets(self, declaration):
        names = []
        for declarator in declaration.children_by_field_name("declarator"):
            if declarator.type == "init_declarator":
                value = declarator.child_by_field_name("value")
                if value is not None:
                    names += self.targets(value)
                name = declared_name(declarator.child_by_field_name("declarator"))
                if name:
                    names.append(name)
        return self.unique(names)

    # The variables an expression may set: those it assigns or increments,
    # and those it passes to a function, which may change them through a pointer.
    def targets(self, node):
        names = []

        def base(target):
            while target is not None and target.type in ("subscript_expression", "field_expression", "parenthesized_expression"):
                if target.type == "field_expression" and text(target.child_by_field_name("operator") or target) == "->":
                    return
                if target.type == "subscript_expression":
                    target = target.child_by_field_name("argument")
                elif target.type == "field_expression":
                    target = target.child_by_field_name("argument")
                else:
                    target = target.named_children[0] if target.named_children else None
            if target is not None and target.type == "identifier":
                names.append(text(target))

        def walk(e):
            if e.type in ("compound_statement", "compound_literal_expression"):
                return
            if e.type == "assignment_expression":
                base(e.child_by_field_name("left"))
            elif e.type == "update_expression":
                base(e.child_by_field_name("argument"))
            elif e.type == "call_expression":
                function = e.child_by_field_name("function")
                arguments = e.child_by_field_name("arguments")
                if arguments is not None and not (function is not None and text(function) in FREEING_FUNCTIONS):
                    for argument in arguments.named_children:
                        if argument.type == "identifier":
                            names.append(text(argument))
                        elif argument.type == "pointer_expression" and text(argument.child_by_field_name("operator")) == "&":
                            base(argument.child_by_field_name("argument"))
            for child in e.children:
                walk(child)

        walk(node)
        return self.unique(names)

    def unique(self, names):
        result = []
        for name in names:
            if name in self.names and name not in result:
                result.append(name)
        return result

    def set_expression(self, n, name):
        return '__worlds_set(%d, "%s", %s)' % (n, name, name)

    def set_expressions(self, n, names):
        return ", ".join(self.set_expression(n, name) for name in names)

    def set_statements(self, n, names):
        return "".join(" %s;" % self.set_expression(n, name) for name in names)


if __name__ == "__main__":
    with open(sys.argv[1], "rb") as file:
        sys.stdout.write(Rewriter(file.read()).rewrite())
