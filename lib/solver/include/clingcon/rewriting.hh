// {{{ MIT License
//
// Copyright 2020 Roland Kaminski
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to
// deal in the Software without restriction, including without limitation the
// rights to use, copy, modify, merge, publish, distribute, sublicense, and/or
// sell copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
// FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
// IN THE SOFTWARE.
//
// }}}

#ifndef CLINGCON_REWRITING_H
#define CLINGCON_REWRITING_H

#include <clingo/ast.hh>

#include <functional>
#include <string>
#include <vector>

//! @file clingcon/rewriting.hh
//! This module contains functions for rewriting non-ground constraints.
//!
//! @author Roland Kaminski

namespace Clingcon {

using NodeCallback = std::function<void(Clingo::AST::Node ast)>;

//! State kept between calls to transform().
struct RewriteState {
    //! The number of objective directives rewritten so far.
    size_t directives = 0;
    //! The parameters of the current program part.
    std::vector<std::string> params;
};

//! Transform the given statement with csp constraints and pass it on to the
//! given callback.
//!
//! Optionally shifts constraints from rule bodies into heads of integrity
//! constraints if possible. The elements of theory atoms are rewritten to
//! obtain multiset semantics. The state has to be kept between calls for the
//! statements of a program to keep identical objective directives apart.
void transform(Clingo::Library const &lib, Clingo::AST::Node const &ast, RewriteState &state, NodeCallback const &cb,
               bool shift);

} // namespace Clingcon

#endif // CLINGCON_REWRITING_H
