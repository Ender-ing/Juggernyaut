/// <reference types="tree-sitter-cli/dsl" />

module.exports = grammar({
    name: 'diag_codes',

    extras: _ => [/[ \t\r\n]+/],

    rules: {
        list: $ => repeat($.code),

        code: $ => seq(
            field('id', $.id),
            choice($.function, $.static)
        ),

        function: $ => seq(
            '[',
            optional(seq(
                $.variable_def,
                repeat(seq(',', $.variable_def))
            )),
            ']',
            ':',
            repeat1($.line)
        ),

        static: $ => seq(
            ':',
            repeat1($.line)
        ),

        line: $ => seq(
            '-',
            repeat(choice(
                $.line_content,
                $.line_call_escape,
                $.line_slash_escape,
                $.variable_call
            )),
            optional($._line_close)
        ),

        variable_def: $ => seq(
            field('type', $.variable_type),
            field('name', $.var_name)
        ),

        variable_type: $ => choice(
            $.typ_number,
            $.typ_text
        ),

        typ_number: _ => 'NUM',
        typ_text: _ => 'TXT',

        id: _ => /[0-9]+/,
        var_name: _ => /\$[A-Z_][A-Z0-9_]*/,

        // Inline tokens (must immediately follow '-' or the previous inline token)
        line_content: _ => token.immediate(/[^\r\n$\\]+/),
        line_slash_escape: _ => token.immediate('\\\\'),
        line_call_escape: _ => token.immediate('\\$'),
        variable_call: _ => token.immediate(/\$[A-Z_][A-Z0-9_]*/),
        _line_close: _ => token.immediate(/\r?\n/)
    }
});
